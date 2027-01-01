#include "vessel_data/api/history.hpp"
#include <cmath>
#include <stdexcept>
using namespace helm::vessel;
using namespace std::chrono_literals;
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        if (!(x)) throw std::runtime_error(#x);                                                              \
    } while (false)
int main() {
    Series samples;
    samples.add({1s, 359, 0, 11}, 2min);
    samples.add({2s, 1, 0, 11}, 2min);
    CHECK(std::abs(samples.at(1500ms, 1s, Q::HeadingTrueDeg)->value) < .001);
    CHECK(!samples.at(1500ms, 500ms, Q::HeadingTrueDeg));
    samples.add({3s, 10, 0, 12}, 2min);
    CHECK(!samples.at(2500ms, 1s, Q::HeadingTrueDeg));
    samples.interrupt();
    samples.add({4s, 11, 0, 12}, 2min);
    CHECK(!samples.at(3500ms, 1s, Q::HeadingTrueDeg));
    samples.add({1s, 20, 179, 12}, 2min);
    samples.add({2s, 21, -179, 12}, 2min);
    CHECK(!samples.at(3s, 1s, Q::Position));
    auto p = samples.at(1500ms, 1s, Q::Position);
    CHECK(p && p->value == 20.5 && std::abs(p->longitude) == 180);
    samples.add({200s, 30, 10, 12}, 2min);
    CHECK(!samples.at(1s, 1s, Q::Position));
}
