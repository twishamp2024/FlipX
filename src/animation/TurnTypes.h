#pragma once

#include <QMetaType>
#include <QObject>

namespace flipx {

// Enumerations shared between the animation engine, the reader and QML.
namespace turn {
Q_NAMESPACE

enum class Direction { Forward, Backward };
Q_ENUM_NS(Direction)

// Which part of the page the user grabbed. Bottom/Top are the outer corners;
// Edge is anywhere along the outer edge (vertical fold), also used for
// programmatic turns when no corner is involved.
enum class Corner { Bottom, Top, Edge };
Q_ENUM_NS(Corner)

} // namespace turn

using TurnDirection = turn::Direction;
using GrabCorner = turn::Corner;

// The pages visible at one time.
//   Double-page layout: `first` = left page, `second` = right page.
//   Single-page layout: `first` = the page, `second` = -1.
// -1 marks an empty slot (e.g. the blank left side next to a cover page).
struct Spread {
    Q_GADGET
    Q_PROPERTY(int first MEMBER first)
    Q_PROPERTY(int second MEMBER second)
public:
    int first = -1;
    int second = -1;

    bool isEmpty() const { return first < 0 && second < 0; }
    bool contains(int page) const { return page >= 0 && (first == page || second == page); }
    // Lowest valid page in the spread, or -1.
    int lowest() const
    {
        if (first < 0) return second;
        if (second < 0) return first;
        return first < second ? first : second;
    }
    friend bool operator==(const Spread& a, const Spread& b) { return a.first == b.first && a.second == b.second; }
    friend bool operator!=(const Spread& a, const Spread& b) { return !(a == b); }
};

} // namespace flipx

Q_DECLARE_METATYPE(flipx::Spread)
