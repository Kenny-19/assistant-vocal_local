// Amorçage macOS de l'interface (Objective-C++, ~100 lignes) : ouvrir une
// fenêtre, créer la vue Metal, et à chaque image appeler le code C++
// (Controller::update puis drawUi). Aucune logique ici.
//
// Pourquoi Metal ? C'est l'API graphique native du Mac, déjà présente ;
// Dear ImGui fournit le « backend » qui dessine son interface avec.

#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <MetalKit/MetalKit.h>

#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "gui/controller.hpp"
#include "gui/ui.hpp"
#include "imgui.h"
#include "imgui_impl_metal.h"
#include "imgui_impl_osx.h"

static std::unique_ptr<av::gui::Controller> gController;
// Options : --modeles DOSSIER ; --micro démarre l'écoute à l'ouverture ;
// --demo-texte "…" envoie une demande au départ ; --rejouer f.wav rejoue un
// fichier ; --algo flux|fenetres ; --capture image.png [--capture-apres N]
// enregistre la fenêtre à l'image N puis quitte (captures du README).
static std::string gCapturePath;
static std::string gDemoText;
static bool gStartMicro = false;
static std::string gReplayPath;
static int gFrame = 0;
static int gCaptureFrame = 90;  // image à capturer (60 images ≈ 1 s)

// Copie la texture affichée (BGRA 8 bits) dans un PNG.
static bool savePng(id<MTLTexture> texture, const std::string& path) {
    const NSUInteger w = texture.width, h = texture.height;
    std::vector<uint8_t> pixels(w * h * 4);
    [texture getBytes:pixels.data() bytesPerRow:w * 4 fromRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0];
    for (NSUInteger i = 0; i < w * h; ++i) std::swap(pixels[i * 4], pixels[i * 4 + 2]);  // BGRA → RGBA
    unsigned char* planes[] = {pixels.data()};
    NSBitmapImageRep* rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:planes
        pixelsWide:static_cast<NSInteger>(w) pixelsHigh:static_cast<NSInteger>(h) bitsPerSample:8
        samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
        bytesPerRow:static_cast<NSInteger>(w * 4) bitsPerPixel:32];
    NSData* png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    return [png writeToFile:[NSString stringWithUTF8String:path.c_str()] atomically:YES];
}

@interface KennyViewController : NSViewController <MTKViewDelegate, NSWindowDelegate>
@property(nonatomic, strong) id<MTLDevice> device;
@property(nonatomic, strong) id<MTLCommandQueue> queue;
@end

@implementation KennyViewController

- (void)loadView {
    self.device = MTLCreateSystemDefaultDevice();
    self.queue = [self.device newCommandQueue];
    MTKView* view = [[MTKView alloc] initWithFrame:NSMakeRect(0, 0, 1320, 820) device:self.device];
    view.delegate = self;
    view.preferredFramesPerSecond = 60;
    view.framebufferOnly = gCapturePath.empty();  // la capture doit pouvoir relire l'image
    self.view = view;
}

- (void)viewDidLoad {
    [super viewDidLoad];
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // pas de fichier imgui.ini à côté de l'exécutable
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    // Police système avec accents, guillemets « », flèches et coches ;
    // rastérisée à la résolution de l'écran (Retina) puis ramenée à l'échelle 1.
    const CGFloat backing = NSScreen.mainScreen.backingScaleFactor;
    const float scale = backing > 0 ? static_cast<float>(backing) : 1.0f;
    static const ImWchar ranges[] = {0x0020, 0x024F, 0x2000, 0x206F, 0x2190, 0x21FF, 0x2200, 0x22FF, 0x2700, 0x27BF, 0};
    ImFont* font = io.Fonts->AddFontFromFileTTF("/System/Library/Fonts/Supplemental/Arial Unicode.ttf",
                                                16.0f * scale, nullptr, ranges);
    if (font) io.FontGlobalScale = 1.0f / scale;
    else io.Fonts->AddFontDefault();

    av::gui::applyStyle();
    ImGui_ImplMetal_Init(self.device);
    ImGui_ImplOSX_Init(self.view);
}

- (void)drawInMTKView:(MTKView*)view {
    if (!gController) return;  // fenêtre en cours de fermeture
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(view.bounds.size.width), static_cast<float>(view.bounds.size.height));
    CGFloat backing = view.window.screen.backingScaleFactor;
    if (backing <= 0) backing = NSScreen.mainScreen.backingScaleFactor;
    const auto scale = static_cast<float>(backing);
    io.DisplayFramebufferScale = ImVec2(scale, scale);

    id<MTLCommandBuffer> commands = [self.queue commandBuffer];
    MTLRenderPassDescriptor* pass = view.currentRenderPassDescriptor;
    if (!pass) {
        [commands commit];
        return;
    }
    if (++gFrame == 2) {
        if (!gDemoText.empty()) gController->submitText(gDemoText);
        if (gStartMicro) gController->startVoice();
        if (!gReplayPath.empty()) gController->startReplay(gReplayPath);
    }
    gController->update();  // session vocale, fin des tâches : avant de dessiner

    ImGui_ImplMetal_NewFrame(pass);
    ImGui_ImplOSX_NewFrame(view);
    ImGui::NewFrame();
    av::gui::drawUi(*gController);
    ImGui::Render();

    pass.colorAttachments[0].clearColor = MTLClearColorMake(0.09, 0.09, 0.10, 1.0);
    id<MTLRenderCommandEncoder> encoder = [commands renderCommandEncoderWithDescriptor:pass];
    ImGui_ImplMetal_RenderDrawData(ImGui::GetDrawData(), commands, encoder);
    [encoder endEncoding];
    id<CAMetalDrawable> drawable = view.currentDrawable;
    [commands presentDrawable:drawable];
    [commands commit];
    if (!gCapturePath.empty() && gFrame == gCaptureFrame) {
        [commands waitUntilCompleted];
        const bool ok = savePng(drawable.texture, gCapturePath);
        NSLog(@"Capture %s : %s", ok ? "enregistrée" : "impossible", gCapturePath.c_str());
        [NSApp terminate:nil];
    }
}

- (void)mtkView:(MTKView*)view drawableSizeWillChange:(CGSize)size {
}

- (void)viewWillAppear {
    [super viewWillAppear];
    self.view.window.delegate = self;
}

- (void)windowWillClose:(NSNotification*)notification {
    gController.reset();  // arrête le micro proprement
    ImGui_ImplMetal_Shutdown();
    ImGui_ImplOSX_Shutdown();
    ImGui::DestroyContext();
}

@end

@interface KennyAppDelegate : NSObject <NSApplicationDelegate>
@property(nonatomic, strong) NSWindow* window;
@end

@implementation KennyAppDelegate

- (void)applicationDidFinishLaunching:(NSNotification*)notification {
    // Menu minimal : Cmd-Q pour quitter.
    NSMenu* bar = [NSMenu new];
    NSMenuItem* appItem = [NSMenuItem new];
    [bar addItem:appItem];
    NSMenu* appMenu = [NSMenu new];
    [appMenu addItemWithTitle:@"Quitter Assistant Kenny" action:@selector(terminate:) keyEquivalent:@"q"];
    appItem.submenu = appMenu;
    NSApp.mainMenu = bar;

    self.window = [[NSWindow alloc]
        initWithContentRect:NSMakeRect(0, 0, 1320, 820)
                  styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                            NSWindowStyleMaskResizable | NSWindowStyleMaskMiniaturizable
                    backing:NSBackingStoreBuffered
                      defer:NO];
    self.window.title = @"Assistant Kenny";
    self.window.contentMinSize = NSMakeSize(1180, 720);
    self.window.contentViewController = [[KennyViewController alloc] initWithNibName:nil bundle:nil];
    [self.window center];
    [self.window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)sender {
    return YES;
}

@end

int main(int argc, const char* argv[]) {
    @autoreleasepool {
        av::VoiceOptions options;
        for (int i = 1; i < argc; ++i) {
            if (std::strcmp(argv[i], "--micro") == 0) gStartMicro = true;
            if (i + 1 >= argc) break;
            if (std::strcmp(argv[i], "--modeles") == 0) options.modelsDir = argv[++i];
            else if (std::strcmp(argv[i], "--capture") == 0) gCapturePath = argv[++i];
            else if (std::strcmp(argv[i], "--demo-texte") == 0) gDemoText = argv[++i];
            else if (std::strcmp(argv[i], "--rejouer") == 0) gReplayPath = argv[++i];
            else if (std::strcmp(argv[i], "--capture-apres") == 0) gCaptureFrame = std::atoi(argv[++i]);
            else if (std::strcmp(argv[i], "--algo") == 0) {
                if (const auto algo = av::parseAlgorithm(argv[++i])) options.algorithm = *algo;
            }
        }
        gController = std::make_unique<av::gui::Controller>(options);

        NSApplication* app = [NSApplication sharedApplication];
        app.activationPolicy = NSApplicationActivationPolicyRegular;  // icône dans le Dock
        KennyAppDelegate* delegate = [KennyAppDelegate new];
        app.delegate = delegate;
        [app run];
    }
    return 0;
}
