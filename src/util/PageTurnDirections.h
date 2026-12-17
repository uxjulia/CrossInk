#pragma once

#include <cstdint>

namespace PageTurnDirections {
enum class Direction : uint8_t { Left, Right, Up, Down };
enum class Rotation : uint8_t { Portrait, Clockwise, Inverted, CounterClockwise };
constexpr Direction opposite(const Direction direction) {
  constexpr Direction pairs[] = {Direction::Right, Direction::Left, Direction::Down, Direction::Up};
  return pairs[static_cast<uint8_t>(direction)];
}

// Project the button's known portrait position into the axes of the display.
constexpr Direction onScreen(const Direction portrait, const Rotation rotation) {
  using enum Direction;
  constexpr Direction clockwise[] = {Up, Down, Right, Left};
  constexpr Direction inverted[] = {Right, Left, Down, Up};
  constexpr Direction counterClockwise[] = {Down, Up, Left, Right};
  switch (rotation) {
    case Rotation::Clockwise:
      return clockwise[static_cast<uint8_t>(portrait)];
    case Rotation::Inverted:
      return inverted[static_cast<uint8_t>(portrait)];
    case Rotation::CounterClockwise:
      return counterClockwise[static_cast<uint8_t>(portrait)];
    default:
      return portrait;
  }
}
}  // namespace PageTurnDirections
