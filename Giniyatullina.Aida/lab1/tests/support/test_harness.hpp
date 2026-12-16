#pragma once

#include <cstdio>
#include <exception>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace test {

class Failure : public std::exception {
 public:
    explicit Failure(std::string message) : message_(std::move(message)) {}
    const char* what() const noexcept override { return message_.c_str(); }

 private:
    std::string message_;
};

struct Case {
    std::string name;
    std::function<void()> body;
};

inline std::vector<Case>& registry() {
    static std::vector<Case> cases;
    return cases;
}

struct Registrar {
    Registrar(const char* name, void (*body)()) { registry().push_back({name, body}); }
};

template <typename Left, typename Right>
void checkEqual(const Left& expected, const Right& actual, const char* file, int line,
                const char* expression) {
    if (expected == actual) {
        return;
    }
    std::ostringstream message;
    message << file << ':' << line << ": " << expression << " expected '" << expected
            << "', got '" << actual << "'";
    throw Failure(message.str());
}

inline int runAll() {
    int failures = 0;
    for (const Case& testCase : registry()) {
        try {
            testCase.body();
            std::printf("ok   %s\n", testCase.name.c_str());
        } catch (const Failure& failure) {
            ++failures;
            std::printf("FAIL %s: %s\n", testCase.name.c_str(), failure.what());
        } catch (const std::exception& error) {
            ++failures;
            std::printf("FAIL %s: unexpected exception: %s\n", testCase.name.c_str(),
                        error.what());
        }
    }
    std::printf("\n%zu test(s), %d failure(s)\n", registry().size(), failures);
    return failures == 0 ? 0 : 1;
}

}  // namespace test

#define LAB1_TEST(name)                                            \
    static void name();                                            \
    static ::test::Registrar registrar_##name(#name, &name);       \
    static void name()

#define CHECK(condition)                                                              \
    do {                                                                              \
        if (!(condition)) {                                                           \
            throw ::test::Failure(std::string(__FILE__) + ":" +                       \
                                  std::to_string(__LINE__) + ": CHECK(" #condition    \
                                  ") failed");                                        \
        }                                                                             \
    } while (false)

#define CHECK_EQ(expected, actual) \
    ::test::checkEqual((expected), (actual), __FILE__, __LINE__, "CHECK_EQ(" #expected ", " #actual ")")
