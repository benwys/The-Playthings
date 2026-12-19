#pragma once

#include <cmath>
#include <stdexcept>
#include <string>

#define CHECK(...)                                                                                 \
    do {                                                                                           \
        if (!(__VA_ARGS__))                                                                        \
            throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +      \
                                     " " #__VA_ARGS__);                                            \
    } while (false)

inline void near(double actual, double expected) {
    CHECK(std::abs(actual - expected) < 1e-10);
}

template <class Exception, class F> void rejects(F function) {
    try {
        function();
    } catch (const Exception&) {
        return;
    }
    throw std::runtime_error("expected rejection");
}
