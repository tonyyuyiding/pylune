///|
/// Fixed-capacity circular buffer of `Double` samples with O(1) push/pop.
pub struct RingBuffer {
  priv capacity : Int32
  priv buf : FixedArray[Double]
  priv mut head : Int32
  priv mut count : Int32
}

///|
/// Create an empty `RingBuffer` with strictly positive `capacity`.
pub fn RingBuffer::new(capacity : Int32) -> RingBuffer raise @pylune.PyError {
  if capacity <= 0 {
    raise @pylune.PyError::ValueError("RingBuffer capacity must be > 0")
  }
  { capacity, buf: FixedArray::make(capacity, 0.0), head: 0, count: 0, }
}

///|
/// Return the maximum capacity.
pub fn RingBuffer::capacity(self : RingBuffer) -> Int32 {
  self.capacity
}

///|
/// Return the number of elements currently stored.
pub fn RingBuffer::length(self : RingBuffer) -> Int32 {
  self.count
}

///|
/// Push `value` onto the tail, overwriting the oldest element if full.
pub fn RingBuffer::push(self : RingBuffer, value : Double) -> Unit {
  if self.count < self.capacity {
    let tail = (self.head + self.count) % self.capacity
    self.buf[tail] = value
    self.count = self.count + 1
  } else {
    self.buf[self.head] = value
    self.head = (self.head + 1) % self.capacity
  }
}

///|
/// Pop and return the oldest element, or `None` when empty.
pub fn RingBuffer::pop(self : RingBuffer) -> Double? {
  if self.count == 0 {
    return None
  }
  let v = self.buf[self.head]
  self.head = (self.head + 1) % self.capacity
  self.count = self.count - 1
  Some(v)
}

///|
/// Clear all elements without reallocating storage.
pub fn RingBuffer::clear(self : RingBuffer) -> Unit {
  self.head = 0
  self.count = 0
}

///|
/// Read element at logical `index` (supporting negative Python indices).
pub fn RingBuffer::at(
  self : RingBuffer,
  index : Int32,
) -> Double raise @pylune.PyError {
  let resolved = if index < 0 { self.count + index } else { index }
  if resolved < 0 || resolved >= self.count {
    raise @pylune.PyError::IndexError("RingBuffer index out of range")
  }
  let slot = (self.head + resolved) % self.capacity
  self.buf[slot]
}

///|
/// Materialize the elements from oldest to newest as an `Array[Double]`.
pub fn RingBuffer::to_array(self : RingBuffer) -> Array[Double] {
  let out : Array[Double] = Array(capacity=self.count)
  for i in 0..<self.count {
    out.push(self.buf[(self.head + i) % self.capacity])
  }
  out
}

///|
/// Compute the arithmetic mean of buffered elements, or `0.0` when empty.
pub fn RingBuffer::mean(self : RingBuffer) -> Double {
  if self.count == 0 {
    return 0.0
  }
  let mut acc = 0.0
  for i in 0..<self.count {
    acc = acc + self.buf[(self.head + i) % self.capacity]
  }
  acc / self.count.to_double()
}

///|
fn register_ring_buffer(
  m : @pylune.Module,
) -> @pylune.ClassDef[RingBuffer] raise @pylune.PyError {
  let builder : @pylune.ClassBuilder[RingBuffer] = m.def_class(
    "RingBuffer",
    doc="Fixed-capacity O(1) circular buffer backed by MoonBit native memory.",
  )
  builder
  .ctor1((cap : Int32) => RingBuffer::new(cap))
  .method0("capacity", doc="Maximum buffer capacity.", rb => rb.capacity())
  .method1("push", doc="Append a sample, overwriting oldest when full.", (
    rb,
    v : Double,
  ) => rb.push(v))
  .method0("pop", doc="Pop oldest sample or return None.", rb => rb.pop())
  .method0("clear", doc="Reset buffer contents.", rb => rb.clear())
  .method0("to_list", doc="Copy contents into a Python list.", rb => {
    rb.to_array()
  })
  .method0("mean", doc="Arithmetic mean of buffered samples.", rb => rb.mean())
  .len(rb => rb.length())
  .getitem((rb, idx : Int32) => rb.at(idx))
  .eq((a, b) => a.capacity == b.capacity && a.to_array() == b.to_array())
  .repr(rb => {
    let items_str = @debug.to_string(rb.to_array())
    "RingBuffer(capacity=\{rb.capacity}, items=\{items_str})"
  })
  .register()
}
