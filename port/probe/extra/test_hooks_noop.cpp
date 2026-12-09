// Fallback no-op test-harness symbols used when sim_scenario.cpp and
// h3_test_ipc.cpp are excluded from a release-source export.
// Skipped automatically by probe64.sh / winprobe.sh when the test harness is present.
void port_sim_scenario_tick(long, float) {}
extern "C" bool h3_ipc_active = false;
extern "C" void mp_bot_auto_hopper_update(void) {}
