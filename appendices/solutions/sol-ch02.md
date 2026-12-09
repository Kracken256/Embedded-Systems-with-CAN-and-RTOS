### Chapter 2 — Zero-Overhead C++20

#### Exercise 1 — Static image budget

The budget must count each byte once. The given `.rodata` contains both RTTI
descriptors and the eight vtables, so neither can be added on top of it. Define

$$
S_{\text{text}} = S_{\text{.text}} + \left(S_{\text{.rodata}} - S_{\text{rtti}}
- N_v S_v\right)
= 26{,}496 + (4{,}096 - 864 - 224) = 29{,}504\ \text{B}.
$$

The exception term is the two metadata sections only; landing pads are code and
are already inside `.text`:

$$
S_{\text{eh}} = 1{,}152 + 640 = 1{,}792\ \text{B}.
$$

The initial image, flash, and SRAM totals are therefore

$$
S_{\text{image}} = 29{,}504 + 1{,}152 + 2{,}560 + 1{,}792 + 864 + 224
= 36{,}096\ \text{B},
$$

$$
S_{\text{flash}} = 29{,}504 + 1{,}152 + 1{,}792 + 864 + 224
= 33{,}536\ \text{B},
$$

$$
S_{\text{ram}} = 1{,}152 + 2{,}560 + 1{,}024 = 4{,}736\ \text{B}.
$$

| Symbol | Value (B) | Meaning |
| :----- | --------: | :------ |
| \(S_{\text{image}}\) | 36,096 | all sections counted once |
| \(S_{\text{flash}}\) | 33,536 | `.text`, `.rodata`, exception tables, `.data` load image |
| \(S_{\text{ram}}\) | 4,736 | `.data` run image, `.bss`, reserved stack |

The image does not fit: flash is over by

$$
33{,}536 - 32{,}768 = 768\ \text{B}.
$$

SRAM fits with \(8{,}192 - 4{,}736 = 3{,}456\ \text{B}\) free. This is the same
failure shape as the PT-32: flash is exhausted while RAM still has room.

Removing the eight vtables, the RTTI, and the exception metadata removes

$$
8(28) + 864 + 1{,}792 = 224 + 864 + 1{,}792 = 2{,}880\ \text{B}.
$$

The recomputed totals are

$$
S_{\text{image}} = 33{,}216\ \text{B}, \qquad
S_{\text{flash}} = 30{,}656\ \text{B}, \qquad
S_{\text{ram}} = 4{,}736\ \text{B}.
$$

Flash now fits with \(32{,}768 - 30{,}656 = 2{,}112\ \text{B}\) of headroom;
SRAM is unchanged.

The assumptions matter as much as the arithmetic:

1. `.rodata` includes the 864 bytes of RTTI and the 224 bytes of vtables. They
   are subtracted once when forming \(S_{\text{text}}\), or the raw section sum
   is used instead, but never both.
2. `.data` has a flash load image and an SRAM run image. One source byte
   occupies one flash byte and one SRAM byte; the two budgets are separate, so
   this is not double counting.
3. `.bss` occupies SRAM only. It has no flash load image.
4. The 1,024-byte stack is a RAM reservation, not initialized data.
5. `.ARM.exidx` and `.gcc_except_table` are the whole \(S_{\text{eh}}\) term;
   landing-pad instructions are inside `.text` and are not added again.
6. Removing metadata is assumed to leave `.text` unchanged. If `--gc-sections`
   also reclaims vptr stores, landing pads, and RTTI accesses, the saving is
   larger; the conservative calculation does not claim it.

The last assumption is the one a reviewer should challenge with a rebuild.
Section arithmetic predicts; the linker map proves. The difference between the
predicted 2,880 bytes and the observed delta is the code that the source feature
also dragged in.

#### Exercise 2 — Vtable and object layout

The interface has three ordinary virtual functions, `read()`, `write()`, and
`name()`, plus a virtual destructor. The vtable has two header words, three
function slots, and two destructor slots:

$$
S_v = 4\left(2 + n_f + 2\right) = 4(2 + 3 + 2) = 28\ \text{B}.
$$

The offset-to-top word and the `type_info` pointer precede the address point;
the two destructor slots are the complete and deleting destructors. The object
layout is

$$
S_{\text{obj}} = S_{\text{payload}} + 4 + p = 4 + 4 + 0 = 8\ \text{B}.
$$

The payload is one `u32`, and its four-byte size already satisfies the object's
four-byte alignment, so \(p = 0\). Eight implementations produce

| Item | Per class (B) | Eight classes (B) |
| :--- | ------------: | ----------------: |
| vtable | 28 | 224 |
| vptr in one object | 4 | 32 |
| `type_info` object | 8 | 64 |
| name string, padded | 8 | 64 |
| payload | 4 | 32 |
| **vtable plus RTTI** | **44** | **352** |
| **including per-object vptr** | **48** | **384** |

The `type_info` estimate is two words: a vptr and a pointer to the mangled name.
The name `"Sensor"` is six characters plus a null, seven bytes, rounded to eight
for word alignment. A longer class name changes the RTTI column, not the vtable
column. If the implementation uses `dynamic_cast`, the cast routine itself is
code in `.text` and is not part of the 352-byte data term. This table is a
layout estimate; `nm -S` and `readelf -S` give the emitted sizes. The 1,088-byte
term in the Problem also counts vptr stores and longer RTTI names, so it is
larger than the 352-byte ABI data minimum; the audit table separates the terms.

Adding a second polymorphic base with two virtual functions adds one vptr to
every object:

$$
S_{\text{obj}} = S_{\text{payload}} + 4n_{\text{poly}} + p
= 4 + 4(2) + 0 = 12\ \text{B}.
$$

The secondary base needs its own vtable. If it declares only the two ordinary
virtual functions, that table is \(4(2 + 2) = 16\) bytes. If it also declares a
virtual destructor, add the two destructor slots: \(4(2 + 2 + 2) = 24\) bytes.
The number of this-adjustment thunks is one per secondary-base entry point that
must adjust `this`. With two ordinary virtual functions, that is two thunks;
with a virtual destructor as well, the complete and deleting destructors need
their own adjustments, for four. Each thunk is a small code sequence, not a
table word, so it appears in `.text`, not in the vtable-size calculation.

A call through the primary base needs no adjustment and no thunk. That
asymmetry is why multiple inheritance is not simply "one more vtable": the
secondary-base call pays an add-immediate before the indirect branch, and the
object pays a second vptr even when the second base is never used.

#### Exercise 3 — Binary-search bound

Let \(n = \mathit{high} - \mathit{low}\) be the number of candidates. The loop
chooses

$$
\mathit{mid} = \mathit{low} + \left\lfloor \frac{n}{2} \right\rfloor
$$

and performs one comparison, `entries_[mid] < key`. The two possible next
intervals have sizes

$$
n_1 = \left\lfloor \frac{n}{2} \right\rfloor,
\qquad
n_2 = n - \left\lfloor \frac{n}{2} \right\rfloor - 1
= \left\lceil \frac{n}{2} \right\rceil - 1.
$$

For every \(n \ge 2\), the larger is \(n_1 = \lfloor n/2 \rfloor\): at \(n=2\)
the sizes are 1 and 0, at \(n=3\) they are 1 and 1, and at \(n=4\) they are 2 and
1. Therefore the worst-case comparison count \(T(n)\) satisfies

$$
T(0) = 0, \qquad T(1) = 1, \qquad
T(n) = 1 + T\left(\left\lfloor \frac{n}{2} \right\rfloor\right)
\quad (n \ge 2).
$$

Claim: \(T(n) = \lfloor \log_2 n \rfloor + 1\) for \(n \ge 1\). For the base
case, \(T(1) = 1 = 0 + 1\). For the inductive step, let
\(k = \lfloor \log_2 n \rfloor\), so \(2^k \le n < 2^{k+1}\). Then

$$
2^{k-1} \le \left\lfloor \frac{n}{2} \right\rfloor < 2^k,
$$

so the induction hypothesis gives
\(T(\lfloor n/2 \rfloor) = (k-1) + 1 = k\), and

$$
T(n) = 1 + k = \left\lfloor \log_2 n \right\rfloor + 1.
$$

This is the bound on the lower-bound loop. After the loop, `find_index()`
performs at most one more comparison, `key < entries_[low]`, to reject an
insertion point that is not an exact match. The strict worst case is therefore

$$
T_{\text{find}}(N) \le \left\lfloor \log_2 N \right\rfloor + 2.
$$

The extra comparison is necessary with a `<`-only interface: the last loop
comparison establishes `!(entries_[low] < key)`, which does not establish
`!(key < entries_[low])` when the two values are equivalent. The
information-theoretic lower bound for \(N+1\) outcomes is
\(\lceil \log_2(N+1) \rceil = \lfloor \log_2 N \rfloor + 1\), so the
implementation is within one comparison of the optimum.

| \(N\) | Loop bound \(\lfloor \log_2 N \rfloor + 1\) | With equality gate | Linear scan |
| ----: | ------------------------------------------: | -----------------: | ----------: |
| 5 | 3 | 4 | 5 |
| 64 | 7 | 8 | 64 |
| 1000 | 10 | 11 | 1000 |

The linear comparison is the worst case for an unsuccessful scan; an exact
match at the last position also costs \(N\) comparisons. The binary search wins
because the table is sorted, and the table stays sorted by construction: the
`consteval` factory rejects an unsorted non-type template argument.

The boundary tests use a five-entry table \(e_0 < e_1 < e_2 < e_3 < e_4\):

| Case | Key | Expected `find_index` | What it proves |
| :--- | :-- | --------------------: | :------------- |
| first entry | \(e_0\) | 0 | the left edge is reachable |
| last entry | \(e_4\) | 4 | the right valid index is reachable |
| below first | \(< e_0\) | 5 | the gate rejects insertion point 0 |
| above last | \(> e_4\) | 5 | `low == N` exits without a gate |
| interior miss | \(e_1 < k < e_2\) | 5 | an insertion point is not a match |
| duplicate | \(k = e_1 = e_2\) | 1 | lower bound returns the first copy |

The duplicate case assumes the table permits equivalent keys; `sorted()` rejects
only a decrease, so duplicates are legal and the first one wins. If the design
requires unique keys, the factory must reject `!(entries[i-1] < entries[i])` as
well.

The absent result is \(N\), not \(-1\), for four reasons. First,
`find_index()` returns `usize`; \(-1\) would wrap to a large value and require a
signed conversion at every call. Second, \(N\) is the one-past-the-end index and
cannot collide with a valid entry, so the result stays in the closed range
\([0,N]\). Third, `find()` and `contains()` both reduce to one `index < N` test,
with no pointer comparison. Fourth, a signed sentinel would force a second
comparison and a signed/unsigned conversion, which is exactly the kind of
implicit conversion MISRA C++:2023 rejects.

#### Exercise 4 — Write-one-to-clear policy

A write-one-to-clear register clears a bit when software writes a one to it;
writing zero leaves that bit unchanged. The policy therefore writes the caller's
mask directly and never reads the register first.

```cpp
namespace embedded::hal {

struct ReadNone {
  static constexpr bool readable = false;
  static constexpr bool writable = false;
};

struct WriteOneToClear {
  static constexpr bool readable = false;
  static constexpr bool writable = true;

  template <typename RegisterType>
  static void write(typename RegisterType::Value mask) noexcept {
    RegisterType::write(mask);
  }
};

using StatusW1c =
    Register<0x4000'0010u, 4u, Access::write_only>;
using ClearAck =
    PolicyRegister<StatusW1c, ReadNone, WriteOneToClear>;

}  // namespace embedded::hal
```

`ReadNone` supplies the "no read policy" half of the composition. `PolicyRegister`
requires `ReadPolicyType::readable || WritePolicyType::writable`; the
write policy satisfies it. The call

```cpp
embedded::hal::ClearAck::write(embedded::hal::bit(0));
```

emits one store of `0x0000_0001` to the status register. Bit 0 set clears the
ACK flag; the other fifteen low-half bits are zero, so no other flag is touched.

The read rejection happens at three levels. First,
`PolicyRegister<StatusW1c, ReadOnce, WriteOneToClear>` fails the class
`static_assert` because `StatusW1c::access == Access::write_only` and
`ReadOnce::readable` is true. Second, `ClearAck::read()` fails the function
`static_assert` because `ReadNone::readable` is false. Third, even a direct
`StatusW1c::read()` fails the `Register` assertion for a write-only register.
A status register that the hardware permits reading but the driver exposes as
write-only uses `Access::read_write`; the second check still rejects
`ClearAck::read()`, because the policy, not the register, decides the view.

`Field::set(1)` is the wrong operation because it is a read-modify-write:

```cpp
using StatusRw = Register<0x4000'0010u, 4u, Access::read_write>;
using Ack = Field<StatusRw, 0x0000'0001u, 0u>;
Ack::set(1u);  // reads the status register, then writes (raw & ~1) | 1
```

Suppose the status register reads as `0x0000_00F1`, with `ACK` and several
other W1C flags set. `Field::set(1)` computes

$$
\mathit{raw} \mathbin{\&} \lnot 1 \mathbin{|} 1
= 0x0000\_00F1,
$$

and writes that value back. Writing one to every set flag clears all of them,
including flags the driver never intended to acknowledge. If the field were
wider, the masked value would be shifted into place and the same collateral
clear would occur across the field. The correct operation is

```cpp
StatusRw::write(0x0000'0001u);  // clear ACK only
```

or `ClearAck::write(mask)` for the policy view. The zero bits in the mask leave
the corresponding flags unchanged, which is the hardware contract.

The host-test plan uses a fake register with the same static surface as the
target type:

```cpp
struct FakeW1c {
  using Value = u32;
  static constexpr std::uintptr_t address = 0x4000'0010u;
  static constexpr u32 width = 4u;
  static constexpr Access access = Access::write_only;
  static inline u32 reads = 0u;
  static inline u32 writes = 0u;
  static inline u32 last = 0u;

  static Value read() noexcept { ++reads; return last; }
  static void write(Value value) noexcept { ++writes; last = value; }
};
```

Construct `PolicyRegister<FakeW1c, ReadNone, WriteOneToClear>`, call
`write(0x0000_0001u)`, and assert

$$
\mathit{reads} = 0, \qquad \mathit{writes} = 1, \qquad
\mathit{last} = 0x0000\_0001.
$$

The write counter proves exactly one bus store; the read counter proves the
policy did not perform a read-modify-write. A second test uses a read-write
variant of the fake, seeds the raw value with `0x0000_00F1`, calls the
`Field::set` equivalent, and asserts that the recorded write is
`0x0000_00F1`, not `0x0000_0001`; the read counter is 1, which is the
read-modify-write the policy avoids. That is the collateral clear in executable
form. Finally, a scratch translation unit attempts
`ClearAck::read()` and `PolicyRegister<FakeW1c, ReadOnce, WriteOneToClear>` and
must fail to compile with the named assertion messages. The negative build is
the proof of the access rule; a runtime test cannot prove a compile-time
rejection.

#### Exercise 5 — Binary audit and lifetime bug

Each symbol names a source feature and a replacement:

| Symbol | Source feature | Replacement | Audit evidence |
| :----- | :------------- | :---------- | :------------ |
| `_ZTV6Sensor` | virtual functions and a virtual destructor on `Sensor`; the vtable is emitted even if every call is direct | CRTP `SensorBase<Derived>`, or `PolicyRegister` for register access | no `_ZTV*` in `nm`; `sizeof(Adc) == sizeof(payload)` |
| `_ZTI6Sensor` | RTTI for `typeid(sensor).name()`, `dynamic_cast`, or a polymorphic class compiled with RTTI enabled | an explicit `enum class SensorKind : u8` tag and an integer comparison; `-fno-rtti` | no `_ZTI*` or `_ZTS*`; no type-name string |
| `__cxa_atexit` | a static object with a non-trivial destructor, a function-local static, or a type-erased callback whose capture has a destructor | `PlacementBuffer<T>` with explicit `destroy()`, trivial static data, `constexpr` tables | no `__cxa_atexit` or `__cxa_guard_*`; destructor list empty |
| `_Unwind_Resume` | a `throw`, a `try`/`catch`, or a cleanup path for a non-trivial local | `Expected<T, E>` with a tag branch; `-fno-exceptions` | empty `.gcc_except_table`; no `_Unwind_*` in the driver path |
| `operator new` | heap allocation behind `std::function`, `std::shared_ptr`, `std::vector`, `std::string`, or a direct `new` | fixed-capacity `std::array`, `PlacementBuffer<T>`, a static driver table | no `operator new` or `operator delete`; fixed `.bss` |

The vtable and typeinfo replacements are not merely smaller; they remove the
runtime choice that created the cost. A CRTP call is a direct call after a
compile-time cast, and a tag comparison is one integer branch. The exception
replacement is a value with a discriminant, so the caller handles failure on
the normal path. The allocation replacement is static storage, so its capacity
is visible in the map file and its lifetime is explicit.

The `__cxa_atexit` row deserves a separate note. Removing the destructor call
does not remove the registration if a static object still has a non-trivial
destructor. A `PlacementBuffer<T>` whose own destructor is trivial does not
register, because it does not destroy a live `T`; the owner calls `destroy()`
at the point the protocol defines. That is the same contract as a C driver's
`init`/`deinit` pair, and it is why the buffer is not a smart pointer.

Now consider the lifetime bug:

```cpp
template <typename T>
class BadBuffer {
 public:
  template <typename... Args>
  T& emplace(Args&&... args) noexcept {
    ::new (static_cast<void*>(storage_)) T(static_cast<Args&&>(args)...);
    return *reinterpret_cast<T*>(storage_);  // no std::launder
  }

 private:
  alignas(T) std::byte storage_[sizeof(T)];
};
```

`storage_` is an array of bytes, not a `T`. The placement-new expression begins
the lifetime of a `T` nested inside that array and returns a pointer to the new
object. The `reinterpret_cast<T*>(storage_)` instead starts from the address of
the array and produces a pointer to the storage location. After the new object
has been created, that pointer is not automatically a pointer to the new object;
the standard's lifetime rules require `std::launder` when a pointer is computed
from the storage rather than obtained from the new expression. Reading or
writing through the unlaundered pointer is undefined behaviour, even though the
address value is the same on Cortex-M.

The second failure is reuse. Constructing a second `T` in the same storage ends
the first object's lifetime. Any pointer to the first object, including one
saved from the first placement-new expression, is invalid; the second object
needs its own pointer. A buffer that caches the first pointer and reconstructs
without refreshing it reads a dead object. The host test must construct,
destroy, construct a different value, and assert that the second read sees the
second value and that the constructor and destructor counters are balanced.

There are two correct fixes. The first is the chapter's: store the exact pointer
returned by placement new in a member, and use that member in `get()`. The
pointer is obtained from the new expression, so no cast and no launder is
needed. The second is to recompute the address on every access and apply the
launder rule:

```cpp
return *std::launder(reinterpret_cast<T*>(storage_));
```

The second form is correct only while the object whose lifetime began in that
storage is still alive; after reuse it must be recomputed, and it repeats the
cast on every access. The first form costs one four-byte pointer in the buffer
and makes the lifetime proof local to `emplace()` and `destroy()`. On a 32 KiB
part, four bytes is the cheaper side of that trade. The third apparent fix,
casting a runtime integer to `T*`, is not a fix at all: it moves the address into
the program as data, defeats the compile-time address rule, and is the conversion
the HAL layer exists to confine.

The audit closes the loop. `nm` proves the symbols are absent, `size -A` proves
the sections shrank, and the host test proves the replacement performs the same
single register access and the same object construction. A build that merely
compiles with `-fno-exceptions -fno-rtti` proves none of the three.