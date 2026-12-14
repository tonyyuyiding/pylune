///|
/// Immutable 2D vector with automatic Python rich comparison and debug repr.
#derive(Eq, Compare, Debug)
pub struct Vec2 {
  x : Double
  y : Double
}

///|
/// Construct a `Vec2(x, y)` vector.
pub fn Vec2::new(x : Double, y : Double) -> Vec2 {
  { x, y, }
}

///|
/// Construct a diagonal vector `(v, v)`.
pub fn Vec2::splat(v : Double) -> Vec2 {
  { x: v, y: v, }
}

///|
/// Return the `x` coordinate.
pub fn Vec2::x(self : Vec2) -> Double {
  self.x
}

///|
/// Return the `y` coordinate.
pub fn Vec2::y(self : Vec2) -> Double {
  self.y
}

///|
/// Return the squared Euclidean norm `x^2 + y^2`.
pub fn Vec2::norm_sq(self : Vec2) -> Double {
  self.x * self.x + self.y * self.y
}

///|
/// Compute the dot product `self . other`.
pub fn Vec2::dot(self : Vec2, other : Vec2) -> Double {
  self.x * other.x + self.y * other.y
}

///|
/// Return `self + other`.
pub fn Vec2::add(self : Vec2, other : Vec2) -> Vec2 {
  { x: self.x + other.x, y: self.y + other.y, }
}

///|
/// Return `self * factor`.
pub fn Vec2::scale(self : Vec2, factor : Double) -> Vec2 {
  { x: self.x * factor, y: self.y * factor, }
}

///|
/// Algebraic geometric shape supporting Python 3.10+ `match/case`.
#derive(Eq, Debug)
pub(all) enum Shape {
  Origin
  Circle(Double)
  Rectangle(width~ : Double, height~ : Double)
}

///|
/// Compute the 2D area of `shape`.
pub fn shape_area(shape : Shape) -> Double {
  match shape {
    Origin => 0.0
    Circle(r) => 3.141592653589793 * r * r
    Rectangle(width~, height~) => width * height
  }
}
