# tntr

A small header-only C++20 progress-bar view for sized ranges
inspired by [tqdm](https://github.com/tqdm/tqdm).

tntr is derived from the word "tiến trình" which mean "progress" in Vietnamese.

Wrap any sized range/view in `tntr::progress` and iterate it normally. A
progress bar is rendered to `std::cout` while iterating and left at 100% when
the loop finishes.

## Requirements

- C++20 compiler (developed with `g++-14`)
- Standard library with `<ranges>`, `<format>`, and `<chrono>`

## Usage

```cpp
#include "tntr.hpp"
#include <vector>

int main() {
    std::vector<int> xs{1, 2, 3, 4, 5};

    for (auto e : tntr::progress(xs)) {
        // process e
    }
}
```

`tntr::progress` is a range adaptor-like view, so it composes with other views:

```cpp
for (auto e : tntr::progress(xs | std::views::filter([](int n) { return n % 2 == 0; }))) {
    // ...
}
```

The wrapped view must be a `std::ranges::view` and a `std::ranges::sized_range`.
Unsized views (e.g. `std::views::filter` on certain ranges) are not supported
yet.

## Output

The progress line looks like:

```text
 50% [##########----------] 50.00M/100.00M 00:00<00:00 (77.1234M items/s)
```

Fields:

- percentage complete
- 20-character progress bar
- processed / total elements (with K/M/B/T/Q suffixes)
- elapsed time `<` estimated remaining time (`mm:ss` or `hh:mm:ss`)
- processing rate in items per second

Updates are throttled to roughly once every 10 ms so that fast loops are not
slowed down by terminal I/O. The final update is always drawn at 100% and
followed by a newline. The cursor is hidden while running and restored on
completion.

## How it works

`tntr::progress<V>` is a view over `V`. Its iterator increments a processed
counter on each step. Time checks are skipped with an adaptive stride so the
clock is read only about once per millisecond instead of once per element,
which keeps the wrapper overhead low on very large ranges.

## Building the example

```sh
```sh
g++ -std=c++20 -O3 -Wall -Wextra -Wpedantic -o main main.cpp
```
