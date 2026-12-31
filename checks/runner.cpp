#include <cstdlib>
int KROM_SUITE();
#ifdef KROM_ECS_TEST
int RunECSReadPhaseDeathTest(const char*);
#endif

int main(int, char** argv) {
#ifdef KROM_ECS_TEST
#ifdef _WIN32
    _putenv_s("KROM_TEST_BINARY", argv[0]);
#else
    setenv("KROM_TEST_BINARY", argv[0], 1);
#endif
    if (const char* name = std::getenv("KROM_ECS_DEATH_TEST"))
        return RunECSReadPhaseDeathTest(name);
#endif
    return KROM_SUITE();
}