#include "audio/voice_gate.hpp"
#include "test.hpp"

TEST(voix_activation_et_retour_en_veille) {
    av::VoiceGate gate;
    using D = av::VoiceDecision;
    CHECK(gate.receive("ouvre Documents") == D::Ignore);
    CHECK(gate.receive("Kenny ouvre Documents") == D::Execute);
    CHECK(gate.receive("Kenny ?") == D::AwaitCommand);
    CHECK(gate.receive("ouvre Documents") == D::Execute);
    CHECK(gate.receive("ouvre-le") == D::Ignore);
    CHECK(gate.receive("Kenny") == D::AwaitCommand);
    CHECK(gate.receive("") == D::Ignore);
    CHECK(gate.receive("ouvre Documents") == D::Ignore);
    CHECK(gate.receive("Kenny termine la session") == D::Quit);
}
