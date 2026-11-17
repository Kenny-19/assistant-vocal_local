#include "test.hpp"

int main() {
    int failedCases = 0;
    for (const auto& c : test::registry()) {
        const int before = test::failures();
        c.body();
        const bool ok = test::failures() == before;
        if (!ok) ++failedCases;
        std::cout << (ok ? "[ OK ] " : "[FAIL] ") << c.name << '\n';
    }
    const auto total = test::registry().size();
    std::cout << '\n' << (total - static_cast<std::size_t>(failedCases)) << '/' << total
              << " tests réussis\n";
    return failedCases == 0 ? 0 : 1;
}
