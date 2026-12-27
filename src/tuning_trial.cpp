#include "tuning_trial.hpp"
#include <cmath>

namespace motorsport {
const char* trial_state_name(TrialState s) noexcept {
    switch(s) {
    case TrialState::idle:return "idle";
    case TrialState::active:return "active";
    case TrialState::restore_pending:return "restore-pending";
    case TrialState::restored:return "restored";
    case TrialState::refused:return "refused";
    case TrialState::conflict:return "conflict";
    }
    return "invalid";
}
bool TuningTrial::same(const std::optional<ModifierObservation>& o) const noexcept {
    return o && o->identity==baseline_.identity;
}
bool TuningTrial::start(Time now,ModifierBackend& backend,const ModifierObservation& expected,
                        float requested,std::chrono::milliseconds duration) noexcept {
    return start_impl(now,backend,expected,requested,duration,false);
}
bool TuningTrial::start_session(Time now,ModifierBackend& backend,const ModifierObservation& expected,float requested) noexcept {
    return start_impl(now,backend,expected,requested,session_watchdog,true);
}
bool TuningTrial::rearm_session() noexcept {
    if(!session_ || !(restore_verified_ || (state_==TrialState::refused&&!set_attempted_))) return false;
    *this=TuningTrial{};
    return true;
}
unsigned TuningTrial::remaining_seconds(Time now) const noexcept {
    if(state_!=TrialState::active||now>=deadline_)return 0;
    return static_cast<unsigned>(std::chrono::ceil<std::chrono::seconds>(deadline_-now).count());
}
bool TuningTrial::start_impl(Time now,ModifierBackend& backend,const ModifierObservation& expected,
                        float requested,std::chrono::milliseconds duration,bool session) noexcept {
    using namespace std::chrono_literals;
    if (state_!=TrialState::idle) return false; // one shot per plugin session
    baseline_=expected;session_=session;
    requested_bits_=std::bit_cast<uint32_t>(requested);
    const auto original=expected.value();
    if (!expected.identity.handle.valid() || !std::isfinite(original) || !std::isfinite(requested) ||
        original < -99.0f || original > 100.0f || requested < -99.0f || requested > 100.0f ||
        std::abs(requested-original)>20.0f || requested==original || duration<1s ||
        duration>(session?session_watchdog:60s)) {
        state_=TrialState::refused; reason_="invalid-bounds"; return false;
    }
    const auto current=backend.observe(expected.identity.handle);
    if (!same(current)||current->bits!=baseline_.bits) {
        state_=TrialState::refused; reason_="baseline-or-identity-changed"; return false;
    }
    last_time_=now; deadline_=now+duration;
    // Record pending state before issuing a write, so an uncertain response
    // cannot be treated as proof that no change occurred.
    state_=TrialState::restore_pending; reason_="uncertain-set";
    const auto result=backend.write(expected.identity,expected.bits,requested);
    set_attempted_=result.attempted;
    if (!set_attempted_) { state_=TrialState::refused; reason_="backend-refused-before-invocation"; return false; }
    set_verified_=result.attempted && result.native_ok && same(result.readback) && result.readback->bits==requested_bits_;
    if (set_verified_) { live_=requested_bits_;state_=TrialState::active; reason_=session?"menu-session":"timed-trial"; return true; }
    // Even a refused/failed invocation may have changed data; independently
    // observe and restore only a value we recognize as our own.
    tick(now,backend,true);
    return false;
}
void TuningTrial::tick(Time now,ModifierBackend& backend,bool cancel) noexcept {
    using namespace std::chrono_literals;
    if (!pending()) return;
    // A long callback gap or clock reversal is not continuous ownership.
    if (now<last_time_ || (session_&&now-last_time_>2s)) cancel=true;
    last_time_=now;
    const auto current=backend.observe(baseline_.identity.handle);
    if (!same(current)) {
        live_.reset();
        state_=TrialState::restore_pending; reason_="original-identity-unavailable"; return;
    }
    live_=current->bits;
    if (current->bits==baseline_.bits) {
        state_=TrialState::restored; restore_verified_=true; reason_="baseline-observed"; return;
    }
    if (current->bits!=requested_bits_) {
        state_=TrialState::conflict; reason_="unexpected-modifier-not-overwritten"; return;
    }
    if (state_==TrialState::active && !cancel && now<deadline_) return;
    if (state_==TrialState::active) reason_=cancel?"cancel":"deadline";
    state_=TrialState::restore_pending;
    const auto result=backend.write(baseline_.identity,requested_bits_,baseline_.value());
    restore_attempted_=restore_attempted_||result.attempted;
    live_=same(result.readback)?std::optional<uint32_t>(result.readback->bits):std::nullopt;
    if (same(result.readback) && result.readback->bits==baseline_.bits) {
        state_=TrialState::restored; restore_verified_=true;
    }
}
}
