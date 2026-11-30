// Pilote audio macOS. Objective-C++ uniquement là où le système l'impose
// (AVAudioEngine pour le micro, Speech pour la transcription) ; toute la
// logique (détection, fin de phrase, intention, exécution) est en C++.

#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>
#import <Speech/Speech.h>

#include "audio/mac_voice.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "audio/voice_gate.hpp"
#include "audio/wake_word.hpp"
#include "audio/wav_file_source.hpp"
#include "core/text.hpp"
#include "dsp/vad.hpp"

// Résultat d'une transcription, rempli par le rappel d'Apple Speech (sur le
// thread principal, car recognizer.queue = mainQueue).
@interface AVRecognitionResult : NSObject
@property(nonatomic) BOOL done;
@property(nonatomic, copy) NSString* text;
@property(nonatomic, strong) NSError* error;
@end
@implementation AVRecognitionResult
@end

namespace {

using Clock = std::chrono::steady_clock;

void pumpEvents(double seconds = 0.02) {
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:seconds]];
}

// État partagé entre le thread audio (bloc du tap) et le thread principal.
// Le thread audio ne fait que convertir et copier : jamais de calcul lourd
// ni d'attente longue dans un rappel temps réel.
struct SharedAudio {
    std::mutex mutex;
    std::vector<float> samples;                            // 16 kHz mono, pas encore lus
    SFSpeechAudioBufferRecognitionRequest* request = nil;  // demande en cours, ou nil
};

class Microphone {
public:
    bool start(std::string& error) {
        engine_ = [AVAudioEngine new];
        AVAudioInputNode* input = engine_.inputNode;
        AVAudioFormat* format = [input outputFormatForBus:0];
        if (!format.channelCount || format.sampleRate <= 0) {
            error = "Aucune entrée audio disponible.";
            return false;
        }
        AVAudioFormat* target = [[AVAudioFormat alloc] initWithCommonFormat:AVAudioPCMFormatFloat32
                                                                  sampleRate:av::kSampleRate
                                                                    channels:1
                                                                 interleaved:NO];
        AVAudioConverter* converter = [[AVAudioConverter alloc] initFromFormat:format toFormat:target];
        if (!converter) {
            error = "Conversion vers 16 kHz impossible.";
            return false;
        }
        SharedAudio* shared = &shared_;
        const double ratio = av::kSampleRate / format.sampleRate;
        [input installTapOnBus:0 bufferSize:1024 format:format
                         block:^(AVAudioPCMBuffer* buffer, AVAudioTime*) {
            const auto capacity = static_cast<AVAudioFrameCount>(buffer.frameLength * ratio) + 64;
            AVAudioPCMBuffer* out = [[AVAudioPCMBuffer alloc] initWithPCMFormat:target frameCapacity:capacity];
            __block BOOL consumed = NO;
            NSError* convError = nil;
            [converter convertToBuffer:out error:&convError
                    withInputFromBlock:^AVAudioBuffer*(AVAudioPacketCount, AVAudioConverterInputStatus* status) {
                if (consumed) {
                    *status = AVAudioConverterInputStatus_NoDataNow;
                    return nil;
                }
                consumed = YES;
                *status = AVAudioConverterInputStatus_HaveData;
                return buffer;
            }];
            std::lock_guard<std::mutex> lock(shared->mutex);
            if (!convError && out.frameLength > 0) {
                const float* data = out.floatChannelData[0];
                shared->samples.insert(shared->samples.end(), data, data + out.frameLength);
            }
            if (shared->request) [shared->request appendAudioPCMBuffer:buffer];
        }];
        NSError* startError = nil;
        if (![engine_ startAndReturnError:&startError]) {
            [input removeTapOnBus:0];
            engine_ = nil;
            error = startError.localizedDescription.UTF8String;
            return false;
        }
        return true;
    }

    void stop() {
        if (!engine_) return;
        [engine_ stop];
        [engine_.inputNode removeTapOnBus:0];
        engine_ = nil;
        setRequest(nil);
        drain();
    }

    ~Microphone() { stop(); }

    std::vector<float> drain() {
        std::vector<float> out;
        std::lock_guard<std::mutex> lock(shared_.mutex);
        out.swap(shared_.samples);
        return out;
    }

    void setRequest(SFSpeechAudioBufferRecognitionRequest* request) {
        std::lock_guard<std::mutex> lock(shared_.mutex);
        shared_.request = request;
    }

private:
    AVAudioEngine* engine_ = nil;
    SharedAudio shared_;
};

// Bip de retour (son système ; ce n'est pas une « action », il est joué
// même en simulation).
void beep() {
    av::SpawnRunner().run({{"/usr/bin/afplay", "/System/Library/Sounds/Tink.aiff"}, "bip"});
}

}  // namespace

namespace av {

struct VoiceSession::Impl {
    VoiceOptions options;
    VoiceStatus status;
    SFSpeechRecognizer* recognizer = nil;
    Microphone mic;
    dsp::Mfcc mfcc;
    std::unique_ptr<ScoringWakeDetector> detector;
    dsp::Endpointer endpointer;
    dsp::NoiseFloor noise;
    SFSpeechAudioBufferRecognitionRequest* request = nil;
    SFSpeechRecognitionTask* task = nil;
    AVRecognitionResult* result = nil;
    Clock::time_point deadline;
    int generation = 0;  // invalide les rappels d'autorisation d'un start() précédent

    void fail(std::string message) {
        stopListening();
        mic.stop();
        status.phase = VoicePhase::Error;
        status.message = std::move(message);
    }

    void stopListening() {
        mic.setRequest(nil);
        if (task) [task cancel];
        task = nil;
        request = nil;
        result = nil;
    }

    // Appelé quand les deux autorisations sont accordées.
    void finishStart() {
        status.acoustic = false;
        status.templates = 0;
        try {
            WakeWordConfig config;
            config.algorithm = options.algorithm;
            if (config.algorithm == WakeAlgorithm::Sliding) config.threshold = 1.5f;
            config.threshold = loadThreshold(options.modelsDir, config.algorithm, config.threshold);
            auto templates = loadTemplates(options.modelsDir, mfcc);
            status.templates = templates.size();
            status.threshold = config.threshold;
            detector = makeDetector(std::move(templates), config);
            status.acoustic = true;
        } catch (const std::exception& e) {
            detector.reset();
            status.message = std::string("Pas de modèles (") + e.what() + ") : repli, commence par « Kenny ».";
        }
        std::string error;
        if (!mic.start(error)) {
            fail("Micro : " + error);
            return;
        }
        if (status.acoustic) {
            status.message = "Prêt : dis « Kenny ? »";
            status.phase = VoicePhase::Sleeping;
        } else {
            startListening(false);  // repli : on transcrit tout, VoiceGate filtrera
        }
    }

    void startListening(bool withBeep) {
        stopListening();
        if (withBeep) beep();
        mic.drain();  // on ignore ce qui précède (bip compris)
        request = [SFSpeechAudioBufferRecognitionRequest new];
        request.requiresOnDeviceRecognition = status.onDevice;
        request.shouldReportPartialResults = NO;
        AVRecognitionResult* holder = [AVRecognitionResult new];
        result = holder;
        task = [recognizer recognitionTaskWithRequest:request
            resultHandler:^(SFSpeechRecognitionResult* r, NSError* error) {
                if (holder.done) return;
                if (r.isFinal) holder.text = r.bestTranscription.formattedString;
                holder.error = error;
                holder.done = r.isFinal || error != nil;
            }];
        mic.setRequest(request);
        endpointer.reset();
        status.phase = VoicePhase::Listening;
        if (withBeep || status.acoustic) status.message = "J'écoute ta demande…";
    }

    void backToSleep(std::string message) {
        stopListening();
        if (detector) detector->reset();
        mic.drain();
        if (!message.empty()) status.message = std::move(message);
        if (status.acoustic) status.phase = VoicePhase::Sleeping;
        else startListening(false);
    }
};

VoiceSession::VoiceSession(VoiceOptions options) : impl_(std::make_unique<Impl>()) {
    impl_->options = std::move(options);
}

VoiceSession::~VoiceSession() { stop(); }

const VoiceStatus& VoiceSession::status() const { return impl_->status; }

const ScoringWakeDetector* VoiceSession::detector() const { return impl_->detector.get(); }

void VoiceSession::start() {
    Impl& s = *impl_;
    if (s.status.phase != VoicePhase::Off && s.status.phase != VoicePhase::Error) return;
    s.recognizer = [[SFSpeechRecognizer alloc] initWithLocale:[NSLocale localeWithLocaleIdentifier:@"fr-FR"]];
    if (!s.recognizer) {
        s.fail("Reconnaissance vocale française indisponible.");
        return;
    }
    s.recognizer.queue = [NSOperationQueue mainQueue];
    s.status.onDevice = s.recognizer.supportsOnDeviceRecognition;
    if (!s.status.onDevice && s.options.strictLocal) {
        s.fail("Dictée française locale absente : Réglages › Clavier › Dictée (Français), "
               "ou relance sans --local-uniquement.");
        return;
    }
    s.status.phase = VoicePhase::Starting;
    s.status.message = "Autorisations micro et reconnaissance vocale…";

    // Chaîne d'autorisations asynchrone : chaque réponse revient sur le
    // thread principal ; rien ne bloque l'interface en attendant.
    const int generation = ++s.generation;
    Impl* impl = impl_.get();
    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL micOk) {
        dispatch_async(dispatch_get_main_queue(), ^{
            if (impl->generation != generation || impl->status.phase != VoicePhase::Starting) return;
            if (!micOk) {
                impl->fail("Accès au micro refusé : Réglages › Confidentialité › Microphone.");
                return;
            }
            [SFSpeechRecognizer requestAuthorization:^(SFSpeechRecognizerAuthorizationStatus st) {
                dispatch_async(dispatch_get_main_queue(), ^{
                    if (impl->generation != generation || impl->status.phase != VoicePhase::Starting) return;
                    if (st != SFSpeechRecognizerAuthorizationStatusAuthorized) {
                        impl->fail("Reconnaissance vocale refusée : Réglages › Confidentialité › "
                                   "Reconnaissance vocale.");
                        return;
                    }
                    impl->finishStart();
                });
            }];
        });
    }];
}

void VoiceSession::stop() {
    Impl& s = *impl_;
    ++s.generation;
    s.stopListening();
    s.mic.stop();
    s.detector.reset();
    s.status.phase = VoicePhase::Off;
    s.status.message = "Micro arrêté.";
    s.status.distance = -1.0f;
}

void VoiceSession::listenNow() {
    Impl& s = *impl_;
    if (s.status.phase == VoicePhase::Sleeping || (!s.status.acoustic && s.status.phase == VoicePhase::Listening)) {
        s.startListening(true);
    }
}

void VoiceSession::resume() {
    if (impl_->status.phase == VoicePhase::Busy) impl_->backToSleep("");
}

std::optional<std::string> VoiceSession::poll() {
    Impl& s = *impl_;
    using Phase = VoicePhase;
    if (s.status.phase == Phase::Off || s.status.phase == Phase::Starting || s.status.phase == Phase::Error) {
        return std::nullopt;
    }
    const std::vector<float> samples = s.mic.drain();
    if (!samples.empty()) {
        s.status.levelDb = dsp::levelDb(samples.data(), samples.size());
        // Le bruit de fond n'apprend que hors parole (comme dans le détecteur).
        if (!s.noise.initialized() || s.status.levelDb < s.noise.value() + 8.0f) s.noise.update(s.status.levelDb);
        s.status.noiseDb = s.noise.value();
    }

    switch (s.status.phase) {
        case Phase::Sleeping:
            if (!samples.empty() && s.detector) {
                const bool heard = s.detector->feed(samples.data(), samples.size());
                // -1 : fenêtre non évaluée (silence, sous le bruit de fond).
                const float d = s.detector->lastDistance();
                s.status.distance = std::isfinite(d) ? d : -1.0f;
                if (heard) {
                    char text[64];
                    std::snprintf(text, sizeof text, "« Kenny » détecté (distance %.2f)", s.status.distance);
                    s.startListening(true);
                    s.status.message = text;
                }
            }
            return std::nullopt;

        case Phase::Listening: {
            using State = dsp::Endpointer::State;
            const State state = samples.empty() ? s.endpointer.state()
                                                : s.endpointer.feed(samples.data(), samples.size());
            if (state == State::Timeout) {
                s.backToSleep(s.status.acoustic ? "Rien entendu, retour en veille." : "");
            } else if (state == State::Done || (s.result && s.result.done)) {
                s.mic.setRequest(nil);
                [s.request endAudio];
                s.status.phase = Phase::Transcribing;
                s.status.message = "Transcription…";
                s.deadline = Clock::now() + std::chrono::seconds(5);
            }
            return std::nullopt;
        }

        case Phase::Transcribing: {
            if (!s.result.done) {
                if (Clock::now() > s.deadline) s.backToSleep("Délai de transcription dépassé.");
                return std::nullopt;
            }
            NSError* error = s.result.error;
            NSString* text = s.result.text;
            s.stopListening();
            if (error && error.code != 1110) {  // 1110 : aucune parole reconnue
                s.backToSleep(std::string("Transcription : ") + error.localizedDescription.UTF8String);
                return std::nullopt;
            }
            if (!text.length) {
                s.backToSleep(s.status.acoustic ? "Je n'ai pas compris, retour en veille." : "");
                return std::nullopt;
            }
            s.status.phase = Phase::Busy;
            s.status.message = std::string("Entendu : « ") + text.UTF8String + " »";
            return std::string(text.UTF8String);
        }

        default:
            return std::nullopt;  // Busy : l'audio est ignoré (vidé ci-dessus)
    }
}

int listenOnMac(Assistant& assistant, CommandRunner& feedback, const VoiceOptions& options) {
    @autoreleasepool {
        VoiceSession session(options);
        session.start();
        VoiceGate gate;  // repli sans modèles : le premier mot doit être « Kenny »
        std::string lastMessage;
        auto lastReport = Clock::now();
        if (!session.status().onDevice && session.status().phase != VoicePhase::Error) {
            std::cout << "⚠ Ressources locales françaises absentes : la demande est transcrite par\n"
                         "  les serveurs d'Apple. « Kenny » reste détecté localement.\n"
                         "  Pour du 100 % local : Réglages Système › Clavier › Dictée en français.\n";
        }
        while (true) {
            @autoreleasepool {
                pumpEvents();
                const auto phrase = session.poll();
                const VoiceStatus& st = session.status();
                if (st.message != lastMessage) {
                    lastMessage = st.message;
                    if (!lastMessage.empty()) std::cout << lastMessage << '\n' << std::flush;
                }
                if (st.phase == VoicePhase::Error) return 3;
                if (options.verbose && st.phase == VoicePhase::Sleeping &&
                    Clock::now() - lastReport > std::chrono::seconds(1)) {
                    lastReport = Clock::now();
                    std::cout << "  [niveau " << std::fixed << std::setprecision(0) << st.levelDb
                              << " dB · bruit " << st.noiseDb << " dB · distance " << std::setprecision(2)
                              << st.distance << " / seuil " << st.threshold << "]\n" << std::flush;
                }
                if (!phrase) continue;

                bool run = true;
                if (!st.acoustic) {
                    switch (gate.receive(*phrase)) {
                        case VoiceDecision::Quit: run = false; break;
                        case VoiceDecision::Ignore: session.resume(); continue;
                        case VoiceDecision::AwaitCommand:
                            session.resume();
                            session.listenNow();
                            continue;
                        case VoiceDecision::Execute: break;
                    }
                }
                if (!run || normalize(*phrase).find("termine la session") != std::string::npos) {
                    feedback.run({{"/usr/bin/say", "-v", kVoice, "À bientôt."}, "Dire : À bientôt."});
                    return 0;
                }
                const Report report = assistant.handle(*phrase);
                for (const auto& line : report.log) std::cout << "  • " << line << '\n';
                const std::string answer = spokenFeedback(report);
                if (!answer.empty()) feedback.run({{"/usr/bin/say", "-v", kVoice, answer}, "Dire : " + answer});
                std::cout << (report.ok ? "  ✓ fait\n" : "  ✗ non exécuté\n") << std::flush;
                session.resume();
            }
        }
    }
}

namespace {

bool microphoneAllowedBlocking() {
    __block bool finished = false;
    __block bool allowed = false;
    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL granted) {
        dispatch_async(dispatch_get_main_queue(), ^{
            allowed = granted;
            finished = true;
        });
    }];
    while (!finished) pumpEvents(0.05);
    return allowed;
}

}  // namespace

int recordOnMac(const std::string& directory, int count, const std::string& prefix) {
    @autoreleasepool {
        namespace fs = std::filesystem;
        std::error_code ec;
        fs::create_directories(directory, ec);
        if (ec) {
            std::cerr << "Impossible de créer " << directory << " : " << ec.message() << '\n';
            return 3;
        }
        if (!microphoneAllowedBlocking()) {
            std::cerr << "Accès au micro refusé (Réglages › Confidentialité › Microphone).\n";
            return 3;
        }
        Microphone mic;
        std::string error;
        if (!mic.start(error)) {
            std::cerr << "Micro : " << error << '\n';
            return 3;
        }
        dsp::EndpointConfig endpoint;
        endpoint.silenceToEndMs = 500;
        endpoint.maxSpeechMs = 3000;
        using State = dsp::Endpointer::State;
        int saved = 0, index = 1;
        while (saved < count) {
            char name[32];
            std::snprintf(name, sizeof name, "_%02d.wav", index);
            const std::string path = directory + "/" + prefix + name;
            if (fs::exists(path)) {  // ne jamais écraser un enregistrement
                ++index;
                continue;
            }
            std::cout << "(" << saved + 1 << "/" << count << ") Après le bip, dis le mot une fois…\n"
                      << std::flush;
            beep();
            mic.drain();
            dsp::Endpointer ep(endpoint);
            std::vector<float> audio;
            State state = State::Waiting;
            while (state == State::Waiting || state == State::Speaking) {
                pumpEvents();
                const auto samples = mic.drain();
                audio.insert(audio.end(), samples.begin(), samples.end());
                if (!samples.empty()) state = ep.feed(samples.data(), samples.size());
            }
            const auto speech = dsp::trimSilence(audio);
            if (state == State::Timeout || speech.size() < 1600) {
                std::cout << "  Rien de net entendu, on recommence.\n";
                continue;
            }
            writeWav(path, speech);
            std::cout << "  ✓ " << path << " (" << std::fixed << std::setprecision(2)
                      << static_cast<double>(speech.size()) / kSampleRate << " s)\n";
            ++saved;
            ++index;
            pumpEvents(0.4);
        }
        return 0;
    }
}

}  // namespace av
