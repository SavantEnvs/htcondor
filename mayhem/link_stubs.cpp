// daemon_core.cpp (pulled into libcondor_utils) defines __wrap_exit for daemons that link with
// -Wl,--wrap=exit. We do not wrap exit, so nothing calls __wrap_exit; this only satisfies the linker.
#include <unistd.h>
extern "C" void __real_exit(int status) { _exit(status); }
