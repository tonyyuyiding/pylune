///|
priv struct TestCounter {
  mut value : Int32
  history : Array[Int32]
}

///|
#derive(Eq, Debug)
priv enum TestExpr {
  Num(Int32)
  Add(TestExpr, TestExpr)
}

///|
fn eval_test_expr(e : TestExpr) -> Int32 {
  match e {
    Num(n) => n
    Add(l, r) => eval_test_expr(l) + eval_test_expr(r)
  }
}

///|
test "scalars, unicode strings, bytes, options, and containers roundtrip" {
  @pylune.with_gil(_py => {
    let u : Unit = @pylune.to_py(()).extract()
    inspect(u, content="()")

    let b_true : Bool = @pylune.to_py(true).extract()
    let b_false : Bool = @pylune.to_py(false).extract()
    debug_inspect((b_true, b_false), content="(true, false)")

    let i32_v : Int32 = @pylune.to_py(-42).extract()
    let i64_v : Int64 = @pylune.to_py(9007199254740993L).extract()
    let u32_v : UInt32 = @pylune.to_py(4000000000U).extract()
    let u64_v : UInt64 = @pylune.to_py(18446744073709551615UL).extract()
    inspect(i32_v, content="-42")
    inspect(i64_v, content="9007199254740993")
    inspect(u32_v, content="4000000000")
    inspect(u64_v, content="18446744073709551615")

    let f64_v : Double = @pylune.to_py(3.125).extract()
    let f64_from_int : Double = @pylune.to_py(7).extract()
    debug_inspect((f64_v, f64_from_int), content="(3.125, 7)")

    let text = "Hello 月亮 🌙 MoonBit!"
    let round_text : String = @pylune.to_py(text).extract()
    inspect(round_text, content="Hello 月亮 🌙 MoonBit!")

    let raw_bytes : Bytes = [0x00, 0xff, 0x42, 0x00, 0x7f]
    let round_bytes : Bytes = @pylune.to_py(raw_bytes).extract()
    assert_eq(round_bytes, raw_bytes)

    let some_v : Int32? = @pylune.to_py((Some(99) : Int32?)).extract()
    let none_v : Int32? = @pylune.to_py((None : Int32?)).extract()
    debug_inspect((some_v, none_v), content="(Some(99), None)")

    let arr : Array[String] = ["alpha", "beta", "gamma"]
    let round_arr : Array[String] = @pylune.to_py(arr).extract()
    debug_inspect(round_arr, content="[\"alpha\", \"beta\", \"gamma\"]")

    let mp : Map[String, Int32] = { "x": 10, "y": 20 }
    let round_mp : Map[String, Int32] = @pylune.to_py(mp).extract()
    inspect(round_mp["x"] + round_mp["y"], content="30")

    let tup3 : (Int32, String, Bool) = @pylune.to_py((7, "ok", true)).extract()
    debug_inspect(tup3, content="(7, \"ok\", true)")
  })
}

///|
test "strict bool vs int rejection and integer overflow checks" {
  @pylune.with_gil(_py => {
    let py_true = @pylune.to_py(true)
    try (py_true.extract() : Int32) catch {
      @pylune.PyError::TypeError(msg) =>
        inspect(msg, content="expected int, got 'bool'")
      other => fail("unexpected error: \{other}")
    } noraise {
      _ => fail("expected TypeError when extracting Int from Python bool")
    }

    let too_big_i32 = @pylune.to_py(5000000000L)
    try (too_big_i32.extract() : Int32) catch {
      @pylune.PyError::OverflowError(_) => ()
      other => fail("unexpected error: \{other}")
    } noraise {
      _ => fail("expected OverflowError for 32-bit Int")
    }

    let neg_for_u64 = @pylune.to_py(-1)
    try (neg_for_u64.extract() : UInt64) catch {
      @pylune.PyError::OverflowError(_) => ()
      other => fail("unexpected error: \{other}")
    } noraise {
      _ => fail("expected OverflowError for negative UInt64")
    }
  })
}

///|
test "reverse Python interop and kwargs" {
  @pylune.with_gil(py => {
    let math = py.import_module("math")
    let hypot : Double = math
      .call_method_args("hypot", [@pylune.to_py(3.0), @pylune.to_py(4.0)])
      .extract()
    inspect(hypot, content="5")

    let builtins = py.builtins()
    let sorted_fn = builtins.getattr("sorted")
    let kw : Map[String, @pylune.PyObject] = { "reverse": @pylune.to_py(true) }
    let desc : Array[Int32] = sorted_fn
      .call_with_kwargs([@pylune.to_py([3, 1, 4, 2])], kw)
      .extract()
    debug_inspect(desc, content="[4, 3, 2, 1]")
  })
}

///|
test "Track A Module functions and bidirectional checked exceptions" {
  @pylune.with_gil(_py => {
    let m = @pylune.Module::new_standalone("demo_track_a")
    m.add("VERSION", "0.1.0")
    m.def_fn2("safe_div", doc="Divide two floats safely", (
      a : Double,
      b : Double,
    ) => {
      if b == 0.0 {
        raise @pylune.PyError::ZeroDivisionError("divisor cannot be zero")
      }
      a / b
    })

    let mod_obj = m.as_py_object()
    let ver : String = mod_obj.getattr("VERSION").extract()
    inspect(ver, content="0.1.0")

    let q : Double = mod_obj
      .call_method_args("safe_div", [@pylune.to_py(15.0), @pylune.to_py(2.0)])
      .extract()
    inspect(q, content="7.5")

    try
      mod_obj.call_method_args("safe_div", [
        @pylune.to_py(1.0),
        @pylune.to_py(0.0),
      ])
    catch {
      @pylune.PyError::ZeroDivisionError(msg) =>
        inspect(msg, content="divisor cannot be zero")
      other => fail("expected ZeroDivisionError, got \{other}")
    } noraise {
      _ => fail("expected ZeroDivisionError")
    }
  })
}

///|
test "Track A ClassBuilder stateful methods and Python protocols" {
  @pylune.with_gil(_py => {
    let m = @pylune.Module::new_standalone("demo_cls")
    let counter_cls = m
      .def_class("Counter", doc="Stateful counter")
      .ctor1((start : Int32) => { value: start, history: [start], })
      .method1("add", (c, delta : Int32) => {
        c.value += delta
        c.history.push(c.value)
        c.value
      })
      .method0("current", c => c.value)
      .repr(c => "Counter(\{c.value})")
      .eq((a, b) => a.value == b.value)
      .lt((a, b) => a.value < b.value)
      .len(c => c.history.length())
      .getitem((c, idx : Int32) => {
        guard c.history.get(idx) is Some(v) else {
          raise @pylune.PyError::IndexError("history index out of range")
        }
        v
      })
      .register()

    let py_cls = counter_cls.py_type()
    let c1 = py_cls.call_args([@pylune.to_py(10)])
    let c2 = py_cls.call_args([@pylune.to_py(15)])
    let after : Int32 = c1.call_method_args("add", [@pylune.to_py(5)]).extract()
    inspect(after, content="15")
    inspect(c1.to_py_repr(), content="Counter(15)")
    inspect(c1.py_eq(c2), content="true")
    inspect(c1.len(), content="2")
    let h1 : Int32 = c1.getitem(@pylune.to_py(1)).extract()
    inspect(h1, content="15")
  })
}

///|
test "Track A AdtBuilder with Python 3.10+ structural pattern matching" {
  @pylune.with_gil(py => {
    let m = @pylune.Module::new_standalone("demo_adt")
    let builder : @pylune.AdtBuilder[TestExpr] = m.def_adt(
      "Expr",
      doc="Arithmetic AST",
    )
    let codec = builder.codec()
    let expr_adt = builder
      .variant1("Num", field0="value", (n : Int32) => Num(n))
      .variant2("Add", field0="lhs", field1="rhs", (
        l_obj : @pylune.PyObject,
        r_obj : @pylune.PyObject,
      ) => Add(codec.unwrap(l_obj), codec.unwrap(r_obj)))
      .register()
    ignore(expr_adt)

    m.def_fn1("eval_expr", (obj : @pylune.PyObject) => {
      eval_test_expr(codec.unwrap(obj))
    })

    let builtins = py.builtins()
    let exec_fn = builtins.getattr("exec")
    let ns : Map[String, @pylune.PyObject] = { "m": m.as_py_object() }
    let py_ns = @pylune.to_py(ns)
    let script =
      #|Expr = m.Expr
      #|tree = Expr.Add(Expr.Num(19), Expr.Num(23))
      #|match tree:
      #|    case Expr.Add(Expr.Num(a), Expr.Num(b)):
      #|        matched = a * 100 + b
      #|    case _:
      #|        matched = -1
      #|evaluated = m.eval_expr(tree)
      #|same = (tree == Expr.Add(Expr.Num(19), Expr.Num(23)))
    let _ = exec_fn.call_args([@pylune.to_py(script), py_ns])
    let matched : Int32 = py_ns.getitem(@pylune.to_py("matched")).extract()
    let evaluated : Int32 = py_ns.getitem(@pylune.to_py("evaluated")).extract()
    let same : Bool = py_ns.getitem(@pylune.to_py("same")).extract()
    // Clear exec globals dict so CPython's __builtins__ cycle doesn't retain ns
    let _ = py_ns.call_method0("clear")
    let _ = py.import_module("gc").call_method0("collect")
    debug_inspect((matched, evaluated, same), content="(1923, 42, true)")
  })
}

///|
test "allow_threads and zero-copy DLPack export/import in-place mutation" {
  @pylune.with_gil(_py => {
    let fib20 = @pylune.allow_threads(() => {
      for i = 0, a = 0, b = 1; i < 20; {
        continue i + 1, b, a + b
      } nobreak {
        a
      }
    })
    inspect(fib20, content="6765")

    let backing : FixedArray[Double] = [1.0, 2.0, 3.0, 4.0]
    let py_buf = @pylune.export_dlpack_f64(backing, shape=[2L, 2L])
    let exporter_addr : UInt64 = py_buf.call_method0("data_ptr").extract()

    let tensor : @pylune.DLTensor = py_buf.extract()
    // Prove true zero-copy: importer and exporter point to identical memory!
    assert_eq(tensor.data_addr(), exporter_addr)
    inspect(tensor.ndim(), content="2")
    debug_inspect(tensor.shape(), content="[2, 2]")

    tensor.f64_scale_add_inplace(10.0, 0.5)
    // Mutation through DLPack view immediately reflects in MoonBit's FixedArray!
    debug_inspect(backing, content="<FixedArray: [10.5, 20.5, 30.5, 40.5]>")
    inspect(tensor.f64_sum(), content="102")
    tensor.close()
    inspect(tensor.is_closed(), content="true")
  })
}
