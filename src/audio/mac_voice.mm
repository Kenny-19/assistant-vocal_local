// Pilote audio macOS. Objective-C++ uniquement là où le système l'impose
// (AVAudioEngine pour le micro, Speech pour la transcription) ; toute la
// logique (détection, fin de phrase, intention, exécution) est en C++.

#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>
#import <Speech/Speech.h>

#include "audio/mac_voice.hpp"

#include <chrono>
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

// Les réponses d'autorisation arrivent sur un autre thread : on les ramène
// sur le thread principal et on fait tourner la boucle d'événements en attendant.
bool waitFor(void (^ask)(void (^done)(bool))) {
    __block bool finished = false;
    __block bool allowed = false;
    ask(^(bool ok) {
        dispatch_async(dispatch_get_main_queue(), ^{
            allowed = ok;
            finished = true;
        });
    });
    while (!finished) pumpEvents(0.05);
    return allowed;
}

bool microphoneAllowed() {
    return waitFor(^(void (^done)(bool)) {
        [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio
                                 completionHandler:^(BOOL granted) { done(granted); }];
    });
}

bool speechAllowed() {
    return waitFor(^(void (^done)(bool)) {
        [SFSpeechRecognizer requestAuthorization:^(SFSpeechRecognizerAuthorizationStatus status) {
            done(status == SFSpeechRecognizerAuthorizationStatusAuthorized);
        }];
    });
}

// Bip de retour (son système ; ce n'est pas une « action », il est joué
// même en simulation).
void beep() {
    av::SpawnRunner().run({{"/usr/bin/afplay", "/System/Library/Sounds/Tink.aiff"}, "bip"});
}

// Attend une phrase et la fait transcrire. La fin de phrase est décidée par
// notre Endpointer (énergie, testé), pas par Apple : comportement maîtrisé.
// Renvoie false sur erreur ; `phrase` vide si personne n'a parlé.
bool listenCommand(Microphone& mic, SFSpeechRecognizer* recognizer, bool onDevice,
                   const av::dsp::EndpointConfig& endpoint, std::string& phrase) {
    phrase.clear();
    SFSpeechAudioBufferRecognitionRequest* request = [SFSpeechAudioBufferRecognitionRequest new];
    request.requiresOnDeviceRecognition = onDevice;
    request.shouldReportPartialResults = NO;
    __block bool done = false;
    __block NSString* transcript = nil;
    __block NSError* recognitionError = nil;
    SFSpeechRecognitionTask* task = [recognizer recognitionTaskWithRequest:request
        resultHandler:^(SFSpeechRecognitionResult* result, NSError* error) {
            if (done) return;
            if (result.isFinal) transcript = result.bestTranscription.formattedString;
            recognitionError = error;
            done = result.isFinal || error != nil;
        }];

    mic.drain();  // on ignore ce qui précède (bip compris)
    mic.setRequest(request);
    av::dsp::Endpointer endpointer(endpoint);
    using State = av::dsp::Endpointer::State;
    State state = State::Waiting;
    while (!done && (state == State::Waiting || state == State::Speaking)) {
        pumpEvents();
        const auto samples = mic.drain();
        if (!samples.empty()) state = endpointer.feed(samples.data(), samples.size());
    }
    mic.setRequest(nil);
    [request endAudio];
    if (state == State::Timeout) {
        [task cancel];
        return true;  // silence : phrase vide
    }
    const auto deadline = Clock::now() + std::chrono::seconds(5);
    while (!done && Clock::now() < deadline) pumpEvents();
    if (!done) {
        [task cancel];
        std::cerr << "Délai de transcription dépassé.\n";
        return false;
    }
    if (recognitionError) {
        // Le moteur Apple signale « aucune parole reconnue » par le code 1110.
        if (recognitionError.code == 1110) return true;
        std::cerr << "Transcription : " << recognitionError.localizedDescription.UTF8String << '\n';
        return false;
    }
    if (transcript.length) phrase = transcript.UTF8String;
    return true;
}

void speak(av::CommandRunner& feedback, const std::string& sentence) {
    const auto spoken = feedback.run({{"/usr/bin/say", "-v", av::kVoice, sentence}, "Dire : " + sentence});
    if (!spoken.ok) std::cerr << spoken.error << '\n';
}

bool isQuit(const std::string& phrase) {
    return av::normalize(phrase).find("termine la session") != std::string::npos;
}

// Exécute la demande et donne un retour vocal court pour les dossiers
// (les autres actions parlent déjà via le planificateur).
void execute(av::Assistant& assistant, av::CommandRunner& feedback, const std::string& phrase) {
    std::cout << "Entendu : « " << phrase << " »\n";
    const av::Report report = assistant.handle(phrase);
    for (const auto& line : report.log) std::cout << "  • " << line << '\n';
    std::string answer;
    switch (report.intent.type) {
        case av::IntentType::CreateFolder: answer = "Dossier créé : " + report.intent.folderName; break;
        case av::IntentType::OpenDocuments:
        case av::IntentType::OpenLastFolder: answer = "Dossier ouvert."; break;
        default: break;
    }
    if (!report.ok && report.intent.type != av::IntentType::Unknown) answer = "La commande a échoué.";
    if (!answer.empty()) speak(feedback, answer);
    std::cout << (report.ok ? "  ✓ fait\n" : "  ✗ non exécuté\n") << std::flush;
}

}  // namespace

namespace av {

int listenOnMac(Assistant& assistant, CommandRunner& feedback, const VoiceOptions& options) {
    @autoreleasepool {
        SFSpeechRecognizer* recognizer =
            [[SFSpeechRecognizer alloc] initWithLocale:[NSLocale localeWithLocaleIdentifier:@"fr-FR"]];
        if (!recognizer) {
            std::cerr << "Reconnaissance vocale française indisponible.\n";
            return 3;
        }
        const bool onDevice = recognizer.supportsOnDeviceRecognition;
        if (!onDevice) {
            if (options.strictLocal) {
                std::cerr << "La reconnaissance française locale n'est pas installée sur ce Mac.\n"
                             "Active-la : Réglages Système › Clavier › Dictée, langue Français,\n"
                             "attends la fin du téléchargement, ou relance sans --local-uniquement.\n";
                return 3;
            }
            std::cout << "⚠ Ressources locales françaises absentes : la transcription de la demande\n"
                         "  passe par les serveurs d'Apple. « Kenny » reste détecté localement.\n"
                         "  Pour du 100 % local : Réglages Système › Clavier › Dictée en français.\n";
        }
        if (!microphoneAllowed() || !speechAllowed()) {
            std::cerr << "Accès refusé : Réglages Système › Confidentialité › Microphone et\n"
                         "Reconnaissance vocale : autorise le Terminal, puis relance.\n";
            return 3;
        }
        recognizer.queue = [NSOperationQueue mainQueue];

        // Détecteur acoustique si des modèles existent, sinon repli textuel.
        dsp::Mfcc mfcc;
        std::unique_ptr<DtwWakeWordDetector> detector;
        try {
            WakeWordConfig config;
            config.threshold = loadThreshold(options.modelsDir, config.threshold);
            detector = std::make_unique<DtwWakeWordDetector>(loadTemplates(options.modelsDir, mfcc), config);
            std::cout << "Mot d'activation : MFCC + DTW (" << options.modelsDir << ", seuil "
                      << config.threshold << ").\n";
        } catch (const std::exception& e) {
            std::cout << "Pas de modèles utilisables : " << e.what() << "\n"
                         "Repli : chaque phrase doit commencer par « Kenny ».\n"
                         "Pour créer tes modèles : ./build/assistant --enregistrer modeles 6 kenny\n";
        }

        Microphone mic;
        std::string error;
        if (!mic.start(error)) {
            std::cerr << "Micro : " << error << '\n';
            return 3;
        }
        const dsp::EndpointConfig endpoint;
        std::cout << "Prêt. Dis « Kenny ? », attends le bip, puis ta demande. "
                     "« Termine la session » pour quitter.\n" << std::flush;

        VoiceGate gate;  // utilisé seulement en repli
        auto lastReport = Clock::now();
        while (true) {
            @autoreleasepool {
                if (detector) {
                    pumpEvents();
                    const auto samples = mic.drain();
                    if (samples.empty()) continue;
                    const bool heard = detector->feed(samples.data(), samples.size());
                    if (options.verbose && Clock::now() - lastReport > std::chrono::seconds(1)) {
                        lastReport = Clock::now();
                        std::cout << "  [niveau " << std::fixed << std::setprecision(0)
                                  << dsp::levelDb(samples.data(), samples.size()) << " dB · distance min "
                                  << std::setprecision(2) << detector->bestDistance() << "]\n" << std::flush;
                    }
                    if (!heard) continue;
                    std::cout << "Kenny ? Oui… (distance " << std::fixed << std::setprecision(2)
                              << detector->lastDistance() << ")\n" << std::flush;
                    beep();
                    std::string phrase;
                    if (!listenCommand(mic, recognizer, onDevice, endpoint, phrase)) return 3;
                    if (phrase.empty()) {
                        std::cout << "Rien entendu, retour en veille.\n" << std::flush;
                    } else if (isQuit(phrase)) {
                        speak(feedback, "À bientôt.");
                        return 0;
                    } else {
                        execute(assistant, feedback, phrase);
                    }
                    mic.drain();  // oublie l'audio capté pendant l'action (dont `say`)
                    detector->reset();
                } else {
                    std::string phrase;
                    if (!listenCommand(mic, recognizer, onDevice, endpoint, phrase)) return 3;
                    switch (gate.receive(phrase)) {
                        case VoiceDecision::Quit: speak(feedback, "À bientôt."); return 0;
                        case VoiceDecision::Ignore: continue;
                        case VoiceDecision::AwaitCommand:
                            beep();
                            std::cout << "J'écoute la demande.\n" << std::flush;
                            continue;
                        case VoiceDecision::Execute: execute(assistant, feedback, phrase); break;
                    }
                    mic.drain();
                }
            }
        }
    }
}

int recordOnMac(const std::string& directory, int count, const std::string& prefix) {
    @autoreleasepool {
        namespace fs = std::filesystem;
        std::error_code ec;
        fs::create_directories(directory, ec);
        if (ec) {
            std::cerr << "Impossible de créer " << directory << " : " << ec.message() << '\n';
            return 3;
        }
        if (!microphoneAllowed()) {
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
