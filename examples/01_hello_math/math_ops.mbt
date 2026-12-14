///|
/// Domain errors raised by `hello_math` numerical operations.
#derive(Eq, Debug)
pub(all) suberror MathError {
  DivisionByZero(String)
  NegativeInput(Int32)
}

///|
/// Compute the greatest common divisor of two 64-bit signed integers.
pub fn gcd(a : Int64, b : Int64) -> Int64 {
  let mut x = if a < 0L { -a } else { a }
  let mut y = if b < 0L { -b } else { b }
  while y != 0L {
    let r = x % y
    x = y
    y = r
  }
  x
}

///|
/// Compute the `n`-th Fibonacci number iteratively, raising `MathError` if `n < 0`.
pub fn fib(n : Int32) -> Int64 raise MathError {
  if n < 0 {
    raise MathError::NegativeInput(n)
  }
  if n == 0 {
    return 0L
  }
  let mut prev = 0L
  let mut curr = 1L
  for _ in 1..<n {
    let next = prev + curr
    prev = curr
    curr = next
  }
  curr
}

///|
/// Divide `a` by `b`, raising `MathError::DivisionByZero` when `b == 0.0`.
pub fn safe_divide(a : Double, b : Double) -> Double raise MathError {
  if b == 0.0 {
    raise MathError::DivisionByZero("divisor must be non-zero")
  }
  a / b
}

///|
/// Return `(min, max, mean)` for `values`, or `None` when `values` is empty.
pub fn summary_stats(values : Array[Double]) -> (Double, Double, Double)? {
  if values.is_empty() {
    return None
  }
  let mut lo = values[0]
  let mut hi = values[0]
  let mut total = 0.0
  for v in values {
    if v < lo {
      lo = v
    }
    if v > hi {
      hi = v
    }
    total = total + v
  }
  Some((lo, hi, total / values.length().to_double()))
}

///|
/// Count occurrences of each string in `words`.
pub fn word_frequencies(words : Array[String]) -> Map[String, Int32] {
  let counts : Map[String, Int32] = Map([], capacity=words.length())
  for w in words {
    match counts.get(w) {
      Some(c) => counts[w] = c + 1
      None => counts[w] = 1
    }
  }
  counts
}

///|
/// Format a UTF-8 greeting using a labeled parameter and an optional prefix.
pub fn format_greeting(name~ : String, prefix~ : String = "Hello") -> String {
  "\{prefix}, \{name}!"
}
