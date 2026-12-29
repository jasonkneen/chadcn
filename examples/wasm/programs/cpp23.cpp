// Plain C++23: the standard library is built into the compiler.
#include <algorithm>
#include <expected>
#include <print>
#include <ranges>
#include <string>
#include <vector>

std::expected<int, std::string> parse(std::string_view text) {
    int value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') return std::unexpected(std::format("'{}' is not a number", text));
        value = value * 10 + (c - '0');
    }
    return value;
}

int main() {
    const auto primes = std::views::iota(2, 60) | std::views::filter([](int n) {
                            return std::ranges::none_of(std::views::iota(2, n), [n](int d) { return d * d <= n && n % d == 0; });
                        });
    std::print("Primes:");
    for (int prime : primes) std::print(" {}", prime);
    std::println("\n");

    for (const auto* text : {"42", "forty-two"}) {
        if (const auto value = parse(text)) std::println("{} doubled is {}", text, *value * 2);
        else std::println("error: {}", value.error());
    }
}
