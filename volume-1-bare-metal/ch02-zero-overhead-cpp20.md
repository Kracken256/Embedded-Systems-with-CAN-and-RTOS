## Zero-Overhead C++20

::: {.chaptermeta}
Chapter 2 of 37 · Volume I · test_ch02
:::

The PT-32 pressure transmitter is a two-wire 4–20 mA sensor node built on an
STM32G030F6: 32 KiB of flash, 8 KiB of SRAM, and a release build that must fit
both. Its C driver fitted with 5,280 bytes to spare; the C++ port did not. The
linker stopped with `region 'FLASH' overflowed by 2528 bytes`, and the map file
showed why: eight vtables, RTTI records for the sensor classes, unwind tables
around every driver entry point, a `std::function` manager and invoker per
callback, guard variables for function-local statics, and an `__cxa_atexit`
chain for objects whose destructors never run on a watchdog reset.

None of those bytes implements the sensor protocol. Each is the ABI's
implementation of a language feature the source used. The compiler was not
bloated; it was obedient. The team had measured source lines and assumed
"modern C++" meant "compile-time C++".

::: {.designcard title="Core invariant"}
A C++ abstraction is zero-overhead when every feature maps to the machine
instruction the C version needs and emits no runtime support.
:::

### Learning Objectives

By the end of this chapter the reader can:

1. Identify the bytes the ARM EABI emits for virtual functions, RTTI, exceptions,
   guard variables, and static destructors, and locate each in an ELF image.
2. Compute a firmware image budget from section sizes and predict the effect of
   removing a vtable, an unwind table, or a heap-using callback.
3. Build a policy-based register view whose behaviour is chosen at compile time,
   whose object has no data members, and whose access compiles to one load or
   store.
4. Construct a sorted table with a `consteval` factory, reject an unsorted table
   at compile time, and search it in at most \(\lceil \log_2 N \rceil\)
   comparisons.
5. Use aligned static storage, placement new, explicit destruction, `std::array`,
   and `std::span` without allocating, without RTTI, and without registering a
   static destructor.
6. Audit a binary with `size`, `nm`, `readelf`, and `objdump`, and reject an
   abstraction that pulled in `__cxa_*`, `_Unwind_*`, `_ZTV*`, or
   `operator new`.

### The Problem

#### Problem — the 32 KiB transmitter

The PT-32 samples a resistive pressure bridge through an external SPI ADC,
linearises the reading, and drives a 4–20 mA loop. Its C driver used a `switch`
on the part number; each arm called a concrete read function. The C++ port
replaced that switch with an abstract `Sensor` interface and eight derived
classes, replaced the C callback with `std::function<void()>`, wrapped every
read in `try`/`catch`, used `typeid(sensor).name()` in a diagnostic string,
kept the calibration table in a function-local static, and held the active
driver in a `std::shared_ptr<Sensor>`.

Each choice is defensible in a hosted program; in the PT-32 image they cost
7,808 bytes:

| Feature in the C++ port | Emitted support | Flash cost (B) | Per-instance cost (B) |
| :---------------------- | :-------------- | -------------: | --------------------: |
| Eight `Sensor` vtables and vptr stores | vtable slots, offset-to-top, typeinfo pointer, vptr initialisation | 768 | 4 (vptr) |
| RTTI for `typeid(sensor).name()` | `type_info` objects and name strings | 320 | 0 |
| `try`/`catch` around every read | `.ARM.exidx`, `.gcc_except_table`, landing pads | 2,304 | 0 |
| `std::function<void()> on_sample` | manager, invoker, capture storage, `__cxa_atexit` | 1,664 | 16 |
| Function-local calibration table | guard variable and `__cxa_guard_*` code | 448 | 4 |
| Eight driver template instantiations | duplicated policy code | 1,536 | 0 |
| Multiple-inheritance adjustment thunks | this-adjusting thunks | 768 | 0 |
| **Total** | | **7,808** | **20 plus guards** |

The attribution is an audit estimate, not a linker label. The section map is
exact. The image has
27,968 bytes of `.text`, 4,352 bytes of `.rodata`, 1,152 bytes of `.ARM.exidx`,
672 bytes of `.gcc_except_table`, and a 1,152-byte `.data` load image. The flash
total is 35,296 bytes against 32,768, an overflow of 2,528. The 27,488-byte C
driver had no unwinder, no vtable, and no `std::function`.

SRAM moved the same way but did not fail first: 1,152 bytes of `.data`, 2,560
bytes of `.bss`, and a 1,024-byte stack reservation total 4,736 of 8,192. The
extra `.bss` is mostly guards and storage inside the `std::function` objects.

A virtual call needs a table and a pointer in the object. RTTI needs a
descriptor and a name string. An exception needs a range table, a landing pad,
and an unwinder. A `std::function` needs a manager, an invoker, and capture
storage. A function-local static needs a guard and, for a non-trivial
destructor, an `atexit` registration. Each is a contract with the runtime, paid
in bytes whether or not the hot path uses it.

There is also a timing objection. `std::function` may allocate when a capture
exceeds its small buffer, so a callback installed from an interrupt can fail at
the worst moment. `__cxa_atexit` is a shutdown mechanism a watchdog reset never
reaches. Exception unwinding is not part of the sensor's failure model: the node
either completes a conversion or resets. The port had imported a hosted runtime
into a device with no host.

::: {.budget title="Flash budget at the failure"}
32,768 bytes available; 27,488 bytes for the C driver; 5,280 bytes of headroom.
The C++ port spent 7,808 bytes on runtime support and finished 2,528 bytes over
the limit. The 23.8% overhead is larger than the calibration and diagnostic
subsystem it was meant to serve.
:::

### The Solution

The solution is not a compiler flag and not a blanket ban on C++. It is a subset
with a proof obligation: for every abstraction, the source must name the
instruction sequence the C version would use, and the build must show that no
other support code was emitted. Seven replacements carry the chapter:

| Runtime feature | Zero-overhead replacement | What the replacement emits |
| :-------------- | :------------------------ | :------------------------- |
| Virtual dispatch | `PolicyRegister` or CRTP | a direct call or a static function call; no vptr |
| RTTI | an explicit tag in the driver type | an integer comparison |
| Exceptions | `Expected<T, E>` | a branch on a discriminant |
| `std::function` | `noexcept` function pointer plus `void*` context | two words and an indirect call |
| Heap allocation | `PlacementBuffer<T>` or `std::array` | static storage and a constructor call |
| Runtime register address | `RegisterMap<Base, Offset>` | an immediate address |
| Linear table scan | `ConstexprTable<T, N>` | a binary search over static data |

The register layer is the smallest example. Base and offset are template
arguments, so the address folds at compile time. `RegisterMap` checks alignment
and overflow with `static_assert` and never turns the integer into a pointer. A
target adapter passes the address to `Register<Address, Width, Access>`, the one
header allowed to convert.

An access policy is a stateless type. `ReadOnce` performs one bus read per call
and forbids a write; `WriteOnly` performs one bus write and forbids a read;
`Uncached` allows both and keeps no shadow copy. `PolicyRegister` composes one
read and one write policy, checks them against the register's access flags, and
exposes static `read()` and `write()`. There is no vptr, vtable, or object state.
`PolicyPair` demonstrates the member form: `[[no_unique_address]]` lets an empty
policy overlap the payload.

`ConstexprTable<T, N>` owns a sorted `std::array<T, N>`. Its only constructor is
the `consteval` factory `make<Entries>()`, which takes the entries as a non-type
template argument and asserts sortedness. `find_index()` runs a lower-bound
search and returns a match index in \([0, N)\), or \(N\) when absent; `find()`
converts a found index to a pointer, and `contains()` reports presence without a
pointer comparison. The bytes remain in `.rodata`; the saving is the
initialization loop and linear scan, not the data.

`PlacementBuffer<T>` reserves `alignas(T) std::byte storage_[sizeof(T)]`,
constructs a `T` with placement new, stores the exact pointer returned, and
destroys the object explicitly. There is no `operator new`, no free store, and
no `__cxa_atexit`; the destructor is trivial. This replaces a heap-owning
`std::shared_ptr` in a static image.

Finally, errors are values. A fallible operation returns `Expected<T, E>`, and
the caller branches on the tag. `-fno-exceptions` turns an accidental `throw`
into a compile error and `-fno-rtti` removes typeid, but neither removes code
compiled into a library object, nor a vtable a polymorphic class requires. The
audit in Lab 3 is the rest of the proof.

::: {.insight title="Zero overhead is a lower bound"}
The compiler may always emit less code than the source suggests. The claim is
not that it optimizes everything; it is that the abstraction adds no work the C
version would not also do. A `PolicyRegister` access is one load or store
because the hardware requires it. A `ConstexprTable` lookup costs at most
\(\lceil \log_2 N \rceil\) comparisons, because a sorted table cannot be searched
faster by comparison. The claim is
falsifiable: the object code contains the instruction or it does not.
:::

### Theoretical Foundations & Hardware Architecture

#### The ARM EABI object model

The ARM EABI follows the Itanium C++ ABI. On AAPCS32, pointers are four bytes
and the stack is eight-byte aligned. A polymorphic object begins with a vptr at
offset zero, pointing at the vtable's first function slot; offset-to-top and the
`type_info` pointer sit at negative offsets. Three virtual functions plus a
virtual destructor need seven words, 28 bytes. The object pays four bytes for
the vptr even with an empty payload. Multiple inheritance adds a vptr per
polymorphic base and a this-adjustment thunk per secondary-base call.

RTTI adds a `type_info` object, a name string, and a comparison or
`__dynamic_cast` routine; `type_info` is itself polymorphic, so
`typeid(sensor).name()` reaches a virtual function. Exceptions add `.ARM.exidx`
(eight bytes per function the unwinder may inspect), `.gcc_except_table`
(call-site ranges and landing pads), and pads calling `__cxa_begin_catch`,
`__cxa_end_catch`, and `_Unwind_Resume`. A `catch (...)` creates a cleanup path
for every non-trivial local in the try block, and the metadata is in flash even
if nothing is thrown.

A function-local static with a non-trivial initializer needs a guard and
`__cxa_guard_acquire`/`__cxa_guard_release`; a static object with a non-trivial
destructor registers with `__cxa_atexit`, which remains even if the destructor
never runs. `std::function` is type erasure: two pointers, storage, a manager,
and an invoker; a large capture is allocated. `std::shared_ptr` adds an allocated
control block with atomic counts.

`-fno-exceptions` and `-fno-rtti` are translation-unit scoped: they do not
rewrite a library object compiled with exceptions, nor remove a vptr from a
polymorphic class. On ARM, `.ARM.exidx` can survive `-fno-exceptions` as debug
metadata; add `-fno-unwind-tables -fno-asynchronous-unwind-tables` if the budget
requires zero. The linked ELF is the only trustworthy statement.

#### `constexpr`, `consteval`, and odr-use

A `constexpr` variable is usable in a constant expression but is not a promise
of no storage. If it is odr-used---address taken, reference bound, passed by
reference---the compiler emits an object, usually in `.rodata`. A `constexpr`
function may run at compile time for constant arguments and at runtime for
others. `consteval` removes the runtime option; its arguments must be constant
expressions. That is the right tool for a table whose sortedness is a
compile-time precondition. The table object itself is `inline constexpr` and
lives in `.rodata` because lookup happens at runtime; the saving is the
construction loop, not the data.

A class-type non-type template parameter must be structural: public,
non-mutable members and a structural base. `std::array<ErrorEntry, N>` is
structural when `ErrorEntry` is, which is why the test passes the whole table as
a template argument. The `static_assert` in `make` rejects an unsorted array
before code generation. `static_assert` emits nothing; it is the right place for
alignment, overflow, access compatibility, and ordering checks.

#### Static dispatch: CRTP, policies, and empty bases

CRTP replaces a virtual call with a static cast and a direct call.
`SensorBase<Derived>::read()` calls `static_cast<Derived*>(this)->read_impl()`.
When the concrete type is known, the cast is a compile-time adjustment, usually
zero instructions, and `read_impl()` can be inlined. The derived object has no
vptr, so `sizeof(Adc)` is its payload. The cost is loss of runtime
heterogeneity: a `SensorBase<Derived>&` cannot hold an `Adc` and a `Dac`
interchangeably; such a collection needs a fixed-capacity tagged union or a
manual function-pointer table.

Policies take the stateless part. A policy is a type with static functions, not
an object with state. `ReadOnce` and `WriteOnly` forward to the register;
`PolicyRegister` has no data members, so it adds no storage. The compiler
resolves `PolicyRegister<R, ReadOnce, WriteOnly>::read()` to `R::read()`, with
no indirect branch and no table. The policy is selected by type, so a read-only
register cannot use a writable policy and a write-only register cannot use a
readable one.

Concepts make the contract readable: `ReadPolicy<Policy, R>` requires
`Policy::read<R>()` to be `noexcept` and convertible to `R::Value`;
`WritePolicy` requires a `noexcept` `write`. A wrong signature fails at the
declaration. Empty-base optimization and `[[no_unique_address]]` remove the last
byte when a policy is a member; `PolicyPair<EmptyPolicy, u32>` has the size of
`u32`. A standalone empty object has size one, but no such object is created in
the access path. `sizeof(PolicyRegister)` is one; the access is the load or
store.

#### Volatile bit-fields are not a register model

Bit-field layout is implementation-defined: allocation unit, bit order, padding,
and whether a field may straddle a byte. `volatile` makes the access observable
but does not choose the bus transaction. The compiler may read a 32-bit unit,
mask one field, and write it back. On a write-one-to-clear status register, that
writes one to every set flag. A field that straddles a byte may be accessed as a
byte or halfword; a peripheral requiring 32-bit accesses may ignore it or
fault.

C++20's `volatile` is not atomicity, ordering, or a barrier: it does not prevent
a wider access, a second access, or a read-modify-write. On Cortex-M a 32-bit
aligned load or store is atomic at the bus level; a sub-word peripheral access
may not be. `Register<Address, Width, Access>` uses a `volatile` pointer of
exactly `Width`, so `read()` is one load and `write()` one store.
`Field<Register, Mask, Shift>` reads the full register, masks in a `u32`, and
writes it back. For write-one-to-clear bits, write the target mask directly;
`Field::set` reads first.

The register table below is the concrete map for the PT-32's SPI ADC and
chip-select. The addresses are the ones the `RegisterMap` aliases in the test
fold at compile time.

| Address | Register | Bits | Field | Reset | Access | Description |
| :------ | :------- | :--- | :---- | :---- | :----- | :---------- |
| `0x4001_3000` | `SPI1_CR1` | `[0]` | `CPHA` | `0` | RW | Clock phase: `0` first edge, `1` second edge |
| `0x4001_3000` | `SPI1_CR1` | `[1]` | `CPOL` | `0` | RW | Clock polarity: `0` idle low, `1` idle high |
| `0x4001_3000` | `SPI1_CR1` | `[2]` | `MSTR` | `0` | RW | Master mode when `1` |
| `0x4001_3000` | `SPI1_CR1` | `[5:3]` | `BR` | `000` | RW | Baud-rate divider: `000` = \(f_{\text{PCLK}}/2\), `111` = \(/256\) |
| `0x4001_3000` | `SPI1_CR1` | `[6]` | `SPE` | `0` | RW | SPI enable |
| `0x4001_3000` | `SPI1_CR1` | `[8]` | `SSI` | `0` | RW | Internal slave-select level in software mode |
| `0x4001_3000` | `SPI1_CR1` | `[9]` | `SSM` | `0` | RW | Software slave management |
| `0x4001_3008` | `SPI1_SR` | `[0]` | `RXNE` | `0` | RO | Receive buffer not empty; reading `DR` clears it |
| `0x4001_3008` | `SPI1_SR` | `[1]` | `TXE` | `1` | RO | Transmit buffer empty |
| `0x4001_3008` | `SPI1_SR` | `[7]` | `BSY` | `0` | RO | Busy |
| `0x4001_300C` | `SPI1_DR` | `[15:0]` | `DR` | `0x0000` | RW | Data register; a read pops the receive buffer |
| `0x4800_0000` | `GPIOA_MODER` | `[9:8]` | `MODER4` | `00` | RW | PA4 mode; `00` input, `01` output, `10` alternate, `11` analog |
| `0x4800_0000` | `GPIOA_MODER` | `[11:10]` | `MODER5` | `00` | RW | PA5 mode, SPI1 SCK |
| `0x4800_0000` | `GPIOA_MODER` | `[13:12]` | `MODER6` | `00` | RW | PA6 mode, SPI1 MISO |
| `0x4800_0000` | `GPIOA_MODER` | `[15:14]` | `MODER7` | `00` | RW | PA7 mode, SPI1 MOSI |
| `0x4800_0018` | `GPIOA_BSRR` | `[4]` | `BS4` | `0` | WO | Set PA4 high |
| `0x4800_0018` | `GPIOA_BSRR` | `[20]` | `BR4` | `0` | WO | Reset PA4 low |

The reset column is the field reset, not the whole register; GPIO mode reset for
debug pins differs by part. `SPI1_SR` is read-only, `GPIOA_BSRR` write-only, and
`SPI1_DR` read-write; `PolicyRegister` checks those flags at compile time.
`SPI1_DR` is why `ReadOnce` exists: a read pops the buffer and clears `RXNE`, so
a second read loses a sample. The host test proves the abstraction adds no second
access.

#### Lifetime in static storage

A `std::byte` array is storage, not an object. `alignas(T) std::byte
storage_[sizeof(T)]` reserves aligned bytes, but no `T` exists until a
placement-new expression begins its lifetime. `::new (static_cast<void*>(storage_))
T(args...)` constructs the object and returns a `T*`, which `PlacementBuffer`
stores. `object_->~T()` ends the lifetime, and `destroy()` clears the pointer so
a second call is harmless. The buffer's destructor is trivial: it does not
destroy a live `T` or register with `__cxa_atexit`.

`std::launder` matters when the new object's pointer is computed from the
storage address rather than taken from the new expression. After
`reinterpret_cast<T*>(storage_)`, the result may not refer to the new object;
`std::launder` is required. The chapter's buffer stores the pointer returned by
placement new, so `get()` needs neither. Reusing the storage ends the first
lifetime; the second pointer comes from the second new expression. The host test
constructs, destroys, reconstructs, and checks the counters.

The buffer allocates zero heap bytes. `emplace()` calls no allocator; the
storage is a member. `static_assert(std::is_nothrow_constructible_v<T, Args...>)`
makes the no-unwind contract a compile-time requirement. `std::array` supplies
fixed capacity and `std::span` a non-owning view; `std::vector` and `std::string`
are excluded from the interrupt path because their growth is unbounded.

#### Errors as values and callbacks without type erasure

A fallible operation returns `Expected<T, E>`. Success and error share a
discriminated union; the caller branches on a tag. There is no `throw`, landing
pad, or `__cxa_*` helper. The `Expected` implementation is a union of trivially
copyable and trivially destructible types, so it needs no static registration.
An error type is a scoped enumeration with a fixed underlying type, stable
across compilers.

`std::function` is wrong for an interrupt path because its storage and dispatch
are runtime values. The replacement is a `noexcept` function pointer plus a
`void*` context: a static function, a pointer to a static object, and an
indirect branch. The storage is two words, the dispatch is one `BLX`, and there
is no allocation. A fixed-capacity table of such pairs bounds the dispatch cost
and the capacity. `std::shared_ptr` is excluded for the same reason plus its
control block and atomic counts.

### Mathematical Derivations

#### 1. The static image budget

Let \(S_{\text{text}}\) be the bytes of code and non-RTTI constant data,
\(S_{\text{data}}\) the bytes of initialized writable data, and \(S_{\text{bss}}\)
the bytes of zero-initialized writable data. Let \(S_{\text{eh}}\) be the
exception metadata, \(S_{\text{rtti}}\) the RTTI descriptors and names, and
\(N_v S_v\) the vtables. The static image budget is the sum of the sections the
linker allocates:

$$
S_{\text{image}} = S_{\text{text}} + S_{\text{data}} + S_{\text{bss}}
+ S_{\text{eh}} + S_{\text{rtti}} + N_v S_v.
$$

The identity counts \(S_{\text{data}}\) once. Physically, its load image also
occupies flash and its run image occupies SRAM, so the two memory budgets are
separate:

$$
S_{\text{flash}} = S_{\text{text}} + S_{\text{data}} + S_{\text{eh}}
+ S_{\text{rtti}} + N_v S_v, \qquad
S_{\text{ram}} = S_{\text{data}} + S_{\text{bss}} + S_{\text{stack}}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(S_{\text{image}}\) | total static allocation counted once per section | byte |
| \(S_{\text{text}}\) | code and non-RTTI constant data | byte |
| \(S_{\text{data}}\) | initialized writable data | byte |
| \(S_{\text{bss}}\) | zero-initialized writable data | byte |
| \(S_{\text{eh}}\) | `.ARM.exidx` plus `.gcc_except_table`; landing pads are code in `.text` | byte |
| \(S_{\text{rtti}}\) | `type_info` objects and name strings | byte |
| \(N_v\) | number of polymorphic classes with a vtable | class |
| \(S_v\) | bytes per vtable | byte/class |
| \(S_{\text{flash}}\) | flash occupied by the image | byte |
| \(S_{\text{ram}}\) | SRAM occupied by static data and stack | byte |
| \(S_{\text{stack}}\) | reserved worst-case stack | byte |

The PT-32 build has \(S_{\text{flash}} = 35{,}296\) bytes against 32,768, so
the overflow is 2,528 bytes. RAM is
\(1{,}152 + 2{,}560 + 1{,}024 = 4{,}736\) bytes against 8,192, so it is not the
immediate failure. The C driver's \(S_{\text{flash}}\) was 27,488 bytes; the
difference, 7,808 bytes, is the runtime-support term.

#### 2. Vtable and object size

A vtable has two header words, one slot per ordinary virtual function, and two
slots for a virtual destructor. With \(n_f\) ordinary virtual functions, the
vtable size is

$$
S_v = 4\left(2 + n_f + 2\right) = 4\left(n_f + 4\right).
$$

The first term is the offset-to-top word; the second is the `type_info` pointer;
the last is the pair of destructor entries. For \(n_f = 3\), \(S_v = 28\) bytes.
An object with payload \(S_{\text{payload}}\), one vptr, and padding \(p\) has

$$
S_{\text{obj}} = S_{\text{payload}} + 4 + p.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(S_v\) | bytes in one vtable | byte |
| \(n_f\) | ordinary virtual functions in the interface | function |
| \(S_{\text{payload}}\) | bytes of non-virtual data members | byte |
| \(S_{\text{obj}}\) | bytes in one polymorphic object | byte |
| \(p\) | tail padding required by the object's alignment | byte |

For the PT-32 interface, \(n_f = 3\) and \(S_v = 28\) bytes. Eight
implementations need 224 bytes of vtable, and eight objects need 32 bytes of
vptr. The remaining 832 bytes of the 1,088-byte virtual/RTTI term are the
`type_info` objects, name strings, and vptr initialisation. A
multiple-inheritance object adds one vptr per polymorphic base and one
this-adjustment thunk per secondary-base call; the formula becomes
\(S_{\text{obj}} = S_{\text{payload}} + 4n_{\text{poly}} + p\).

#### 3. The binary-search bound

`find_index()` returns one of \(N+1\) outcomes: a match index \(0\) through
\(N-1\), or \(N\) for a key that is absent. A comparison-based search is a
binary decision tree. A tree of height \(h\) has at most \(2^h\) leaves, so a
search that distinguishes \(N+1\) outcomes needs

$$
2^{C(N)} \ge N+1, \qquad C_{\min}(N) = \left\lceil \log_2(N+1) \right\rceil.
$$

For \(N \ge 1\), let \(k = \lfloor \log_2 N \rfloor\). Then
\(2^k \le N < 2^{k+1}\), so \(N+1 \le 2^{k+1}\) and \(N+1 > 2^k\). Therefore
\(\lceil \log_2(N+1) \rceil = k+1\), which gives the bound on the lower-bound
loop:

$$
C_{\max}(N) = \left\lfloor \log_2 N \right\rfloor + 1.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(N\) | number of sorted entries | entry |
| \(C(N)\) | comparisons in the worst case | comparison |
| \(C_{\min}(N)\) | information-theoretic lower bound | comparison |
| \(C_{\max}(N)\) | worst case of the lower-bound loop | comparison |
| \(k\) | \(\lfloor \log_2 N \rfloor\) | exponent |

For \(N=5\), \(C_{\max}=3\); for \(N=64\), \(C_{\max}=7\); for \(N=1000\),
\(C_{\max}=10\). The terminal equality gate costs at most one more comparison,
so the implementation is within one comparison of \(C_{\min}\). A linear scan of
1000 entries takes up to 1000 comparisons. The binary search is not free; it is
the algorithmic cost the C version would also pay. Its zero-overhead property
is that it adds no allocation, no initialization loop, and no runtime support
beyond the table's bytes.

#### 4. Placement-buffer footprint

`PlacementBuffer<T>` stores \(S_T\) bytes of aligned storage followed by an
\(S_p\)-byte pointer. The class size is rounded up to the alignment \(A_T\):

$$
S_{\text{buf}} = A_T \left\lceil \frac{S_T + S_p}{A_T} \right\rceil.
$$

The storage begins at an offset that is a multiple of \(A_T\), so the pointer
returned by placement new is correctly aligned. On Cortex-M, \(S_p = 4\) bytes.
For a payload with \(S_T = 8\) and \(A_T = 8\), the buffer is
\(8\lceil 12/8\rceil = 16\) bytes.

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(S_T\) | size of the payload type | byte |
| \(S_p\) | size of a pointer | byte |
| \(A_T\) | alignment of the payload type | byte |
| \(S_{\text{buf}}\) | size of the placement buffer | byte |

The buffer allocates zero heap bytes and performs zero allocator calls. Its
overhead is the pointer plus at most \(A_T - 1\) bytes of padding. The pointer
is the value returned by placement new, so `get()` needs neither a cast from
`std::byte` nor `std::launder`. Removing it would save four bytes on Cortex-M
but would require recomputing the object address and applying the launder rule
on every access.

### Pattern Recognition

| Cue in the failure report | Mechanism to inspect | Test that proves the fix |
| :------------------------ | :------------------- | :----------------------- |
| Flash overflow after adding an abstraction | vtable, RTTI, `.ARM.exidx`, `.gcc_except_table` sizes | `size -A` before and after; remove one feature at a time |
| `nm` shows `__cxa_*`, `_Unwind_*`, `_ZTV*`, `_ZTI*` | exceptions, RTTI, virtual tables | link with the feature removed and confirm the symbols disappear |
| Object size is four bytes larger than its payload | vptr at offset zero | `static_assert(sizeof(T) == sizeof(payload))` for the static-dispatch version |
| `std::function` in an interrupt path | type erasure, possible allocation, manager/invoker | replace with a `noexcept` function pointer and `void*`; confirm no `operator new` |
| Table lookup is linear | unsorted or runtime-built table | `consteval` sorted table plus binary search |
| A write-one-to-clear flag clears unrelated bits | `Field::set` read-modify-write | write the target mask directly; add a W1C policy |
| Placement new then `reinterpret_cast<T*>` | storage reuse and `std::launder` | store the pointer from placement new; test construct/destroy counters |
| `-fno-exceptions` did not shrink the image | library objects compiled with exceptions, or `.ARM.exidx` retained | audit the linked ELF, not the flags |

### Structured Diagrams & Register Maps

The polymorphic driver and the static-dispatch replacement are the two sides of
the invariant:

```
Polymorphic Sensor object (8 B)          .rodata vtable
+----------------------+                 +-----------------------------+
| 0x00  vptr           | --------------->| [0] &Sensor::read           |
| 0x04  sample_count   |                 | [1] &Sensor::write          |
| 0x08  ...            |                 | [2] &Sensor::name           |
+----------------------+                 | [3] &Sensor::~Sensor        |
                                         | [4] &Sensor::~Sensor        |
                                         +-----------------------------+
                                         | [-2] offset-to-top = 0      |
                                         | [-1] typeinfo -> _ZTI6Sensor|
                                         +-----------------------------+

PolicyRegister<R, ReadOnce, WriteOnly>   (empty type; no object emitted)
  read()  -> ReadOnce::read<R>()  -> R::read()  -> LDR
  write() -> WriteOnly::write<R>() -> R::write() -> STR
  no vptr, no vtable, no typeinfo, no unwind entry
```

The polymorphic object's first word points into `.rodata`; the policy object is
empty, so there is no first word to load. The access is the register load or
store itself. The failing image makes the budget concrete:

```
Flash, 32 KiB limit                    SRAM, 8 KiB limit
+----------------------------+         +----------------------------+
| .text          27,968 B    |         | .data          1,152 B     |
| .rodata         4,352 B    |         | .bss           2,560 B     |
| .ARM.exidx      1,152 B    |         | stack          1,024 B     |
| .gcc_except     672 B      |         | free           3,456 B     |
| .data load      1,152 B    |         |                            |
+----------------------------+         +----------------------------+
  total 35,296 B > 32,768 B              total 4,736 B < 8,192 B
  overflow 2,528 B
```

The register table in the previous section is the bit-level map for the SPI and
GPIO path. The table below restates the fields the driver touches.

| Register | Field | Mask | Shift | Access | Driver use |
| :------- | :---- | :--- | :---- | :----- | :--------- |
| `SPI1_CR1` | `CPHA` | `0x0000_0001` | 0 | RW | Select the sampling edge for the ADC's SPI mode |
| `SPI1_CR1` | `CPOL` | `0x0000_0002` | 1 | RW | Match the ADC's idle clock level |
| `SPI1_CR1` | `MSTR` | `0x0000_0004` | 2 | RW | The MCU is the SPI master |
| `SPI1_CR1` | `BR` | `0x0000_0038` | 3 | RW | Keep the bus below the ADC's maximum clock |
| `SPI1_CR1` | `SPE` | `0x0000_0040` | 6 | RW | Enable the peripheral after configuration |
| `SPI1_SR` | `RXNE` | `0x0000_0001` | 0 | RO | A received byte is waiting; reading `DR` clears it |
| `SPI1_SR` | `TXE` | `0x0000_0002` | 1 | RO | The transmit buffer can accept the next byte |
| `SPI1_SR` | `BSY` | `0x0000_0080` | 7 | RO | The bus is busy; do not touch `CS` yet |

The register width is part of the type, not a comment. `SPI1_CR1`, `SPI1_SR`,
and `SPI1_DR` are 32-bit registers at word-aligned addresses; a byte access to
`SPI1_DR` would transfer the wrong amount. The `Register<Address, 4, Access>`
alias fixes the access to a 32-bit `LDR` or `STR`. `Field` performs the mask and
shift in a register, so the compiler sees a full-width read, an AND, an OR, and
a full-width write.

### Implementation — Verified C++20

The implementation is one header, `hal/ch02_mmio_patterns.hpp`, and the host
test. Four mechanisms carry the chapter: an empty policy register, a folded
register map, a compile-time table, and an explicitly managed buffer. The
listings show the part of each that a reviewer must be able to audit.

```cpp
@@EXCERPT:code/include/hal/ch02_mmio_patterns.hpp:130:193@@
```

The header states the deviations a MISRA reviewer will ask about. Placement new
is deliberate: it begins an object's lifetime in static storage and allocates
nothing. `PlacementBuffer` stores the pointer returned by placement new, so
`get()` needs no `reinterpret_cast` or `std::launder`. The only
integer-to-pointer conversion is in `hal/register.hpp`; this header contains
none.

`PolicyRegister` is an empty class template. Its `read()` and `write()` are
static and `noexcept`; the two policies are independent parameters. Four checks
are compile-time: the value is integral, a read-only register has no writable
policy, a write-only register has no readable policy, and the policy provides
the required static function.

`RegisterMap` folds a base and offset at compile time. Its three
`static_assert`s reject a misaligned base, a misaligned offset, and 32-bit
overflow. The address stays an integer until the adapter feeds it to
`Register<...>`, so the map is testable on the host without dereferencing a
peripheral.

`ConstexprTable` has a private constructor and a `consteval` factory. Its
`static_assert` calls `sorted()` on the non-type template argument, so an
unsorted table is rejected before code generation. `find_index()` is the
lower-bound primitive; `find()` returns `nullptr` when absent, and `contains()`
reports presence without a pointer comparison. `view()` returns a
`std::span<const T>` over the storage.

```cpp
@@EXCERPT:code/include/hal/ch02_mmio_patterns.hpp:206:246@@
```

`PlacementBuffer` has an aligned byte array and a pointer. `emplace()` destroys
any live object, constructs the new one, and returns a reference; `destroy()` is
idempotent. The destructor is trivial: at static scope the buffer does not own
the destruction of a live `T`.

```cpp
@@EXCERPT:code/include/hal/ch02_mmio_patterns.hpp:295:336@@
```

The host test substitutes a fake register with the same static surface and
counters for reads and writes. A duplicated access or an accidental
read-modify-write is visible in the counters. The excerpt is the one-access
proof: a read increments exactly one counter and a write exactly one counter.

```cpp
@@EXCERPT:code/tests/test_ch02.cpp:193:217@@
```

The verification command is:

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_ch02.cpp \
    -o /tmp/test_ch02
/tmp/test_ch02
```

The observed result is:

```text
test_ch02: ok
```

The footprint follows from the member sizes:

| Type | Size on Cortex-M | Contents |
| :--- | ---------------: | :------- |
| `PolicyRegister<R, RP, WP>` | 1 B | empty; the size is the addressable-representation minimum |
| `RegisterMap<Base, Offset>` | 1 B | empty; address is a compile-time constant |
| `PolicyPair<EmptyPolicy, u32>` | 4 B | the empty policy overlaps the payload |
| `ConstexprTable<ErrorEntry, 5>` | 20 B | five 4-byte entries; no header |
| `PlacementBuffer<Probe>` | 16 B | 8 B storage, 4 B pointer, 4 B padding |
| `std::span<const T>` | 8 B | pointer and length |

The cost is equally explicit:

| Operation | Worst case | Work |
| :-------- | :--------- | :--- |
| `PolicyRegister::read` / `write` | one register load or store | one instruction |
| `RegisterMap::address` | constant folding | no runtime code |
| `ConstexprTable::find_index` | \(\lceil \log_2 N \rceil\) comparisons | lower-bound search |
| `ConstexprTable::contains` | one index comparison | no pointer arithmetic |
| `PlacementBuffer::emplace` | one constructor | plus one destructor if live |
| `PlacementBuffer::destroy` | one destructor | and one pointer clear |
| `PlacementBuffer::get` | one pointer load | no bounds scan |

MISRA C++:2023 rationale for the header:

- Every narrowing conversion is explicit; width and value type are template
  parameters, not runtime values.
- No pointer arithmetic beyond the array bound; `std::array` and `std::span`
  carry the bound.
- No `reinterpret_cast` in the chapter header. The only integer-to-pointer
  conversion is in `hal/register.hpp`, the documented HAL boundary.
- Placement new is the one documented deviation: it begins a lifetime in static
  storage without allocation. The constructor must be `noexcept`, and
  `destroy()` is the explicit end.
- `std::launder` is unnecessary because the buffer stores the exact pointer
  returned by placement new. Recomputing it from `storage_` would require it.
- No exceptions, RTTI, virtual dispatch in an access path, dynamic allocation,
  or unnamed magic number.
- Policies and `static_assert`s turn access-rule violations into compile errors;
  each access is one `volatile` load or store.
- The factory makes sortedness a precondition; no public path creates an
  unsorted table.

::: {.note title="Flags are not an audit"}
`-fno-exceptions -fno-rtti` are hygiene, not proof. A precompiled library can
contain `__cxa_*` or a vtable, and `.ARM.exidx` can survive as debug metadata.
The proof is the linked ELF: `size -A`, `nm`, `readelf -S`, `objdump -d`. A
forbidden symbol means the abstraction is not zero-overhead.
:::

### Lab 1 — Guided: Compile a constexpr register map

**Goal.** Show that compile-time addresses emit no storage or initialization
code, and that a misaligned map fails the build.

1. Create a scratch translation unit that includes the header and defines the
   SPI aliases:

   ```cpp
   #include "hal/ch02_mmio_patterns.hpp"
   using Spi1Cr1 = embedded::hal::RegisterMap<0x4001'3000u, 0x00u>;
   using Spi1Sr  = embedded::hal::RegisterMap<0x4001'3000u, 0x08u>;
   static_assert(Spi1Cr1::address == 0x4001'3000u);
   static_assert(Spi1Sr::address == 0x4001'3008u);
   ```

2. Compile with `-O2 -c` and inspect the symbol table:

   ```bash
   g++ -std=c++20 -O2 -Icode/include -c scratch.cpp -o scratch.o
   nm -C scratch.o | grep -E 'RegisterMap|Spi1' || true
   size scratch.o
   ```

   No symbol should be emitted for either alias, and no `.data` or `.bss`
   contribution should come from the map.

3. Change the base to `0x4001'3001u` and rebuild. The alignment assertion must
   fail. Restore the base, then change the offset to `0x02u` and observe the
   second assertion.

4. Add a function that performs one read through a `Register<...>` alias,
   disassemble it, and identify the single load. On the host, count fake-register
   reads instead. The deliverable is a table of alias, address, symbol (or
   "none"), instruction, and pass/fail for the misaligned variants.

### Lab 2 — Independent: Replace a virtual interface with a CRTP

**Goal.** Convert a three-function virtual sensor interface to static dispatch
and prove the vtable and unwind metadata disappear without changing observable
behaviour.

Start with an interface that has `read()`, `write()`, and `name()`, a virtual
destructor, and two concrete sensors. Record `sizeof`, the `nm` output for
`_ZTV*` and `_ZTI*`, and the `.ARM.exidx` size. Rewrite it as
`SensorBase<Derived>` with `read_impl()`, `write_impl()`, and `name_impl()`,
keeping the concrete type at the call site. Add a host test that asserts
`sizeof(Adc)` equals the payload size, that each operation performs exactly one
fake-register access, and that the name comparison uses no RTTI.

Compare the builds with `size -A`, `nm -C`, and `readelf -S`. The vtable,
typeinfo, and their `.ARM.exidx` entries must be gone, and behaviour unchanged.
Explain why CRTP is wrong for a runtime-chosen sensor in a heterogeneous array,
and propose a fixed-capacity tagged union or a `{function pointer, context}`
table.

### Lab 3 — Challenge: Audit a binary for runtime helpers

**Goal.** Produce an audit a safety reviewer can reproduce, and show that
removing the source feature removes the symbol.

1. Build the reference image and record the sections:

   ```bash
   arm-none-eabi-size -A build/firmware.elf
   arm-none-eabi-readelf -S build/firmware.elf | \
       grep -E 'ARM.exidx|gcc_except|eh_frame|rodata|text'
   ```

2. List the forbidden or suspicious symbols:

   ```bash
   arm-none-eabi-nm -C --undefined-only build/firmware.elf | \
       grep -E '__cxa|_Unwind|__gxx|_ZTV|_ZTI|operator new|operator delete'
   ```

3. Disassemble the driver entry points and look for `BLX` through a vtable,
   calls to `__cxa_begin_catch`, and landing pads:

   ```bash
   arm-none-eabi-objdump -d build/firmware.elf | \
       grep -E 'blx|__cxa|_Unwind|vldr'
   ```

4. Inject one feature at a time into a scratch copy: a virtual function, a
   `throw`, a `typeid` call, a `std::function` callback, and a function-local
   static with a non-trivial destructor. Rebuild and record the delta in
   `.text`, `.rodata`, `.ARM.exidx`, `.gcc_except_table`, `.data`, and `.bss`.
   Remove the feature and confirm the delta returns to zero, or explain any
   residual table.

The deliverable is an audit table: symbol or section, byte cost, source
feature, replacement, and pass/fail. The audit passes only with no `__cxa_*`,
no `_Unwind_*`, no `_ZTV*` or `_ZTI*` in the driver path, and an empty
`.gcc_except_table`. If `.ARM.exidx` remains, state whether debugging requires
it and whether the budget affords it.

### Common Pitfalls

::: {.pitfall title="Pitfall 1 — Assuming `constexpr` means no storage"}
**Root cause.** A `constexpr` variable that is odr-used has an address and
therefore an object in `.rodata`; a `constexpr` function can still be called at
runtime. **Symptom.** The source claims "compile-time" but `nm` shows the object
and `size` grows. **Fix.** Use `consteval` for mandatory compile-time
evaluation, avoid taking its address, and inspect the object file.
:::

::: {.pitfall title="Pitfall 2 — Using a `volatile` bit-field for a peripheral"}
**Root cause.** Bit-field layout and access width are implementation-defined,
and the compiler may perform a read-modify-write of the whole storage unit.
**Symptom.** A write to one status field clears unrelated write-one-to-clear
flags, or a 32-bit peripheral receives a byte access. **Fix.** Use
`Register<Address, Width, Access>` for the full-width access and `Field` for an
explicit mask and shift. For write-one-to-clear bits, write the target mask
directly; do not call `Field::set`, which reads first.
:::

::: {.pitfall title="Pitfall 3 — Placement new without a lifetime contract"}
**Root cause.** `std::byte` storage is not a `T`; a pointer computed from the
storage address after placement new may need `std::launder`, and a second
construction invalidates pointers to the first object. **Symptom.** The test
reads a stale object, the destructor runs twice, or the alignment is wrong on a
target with stricter alignment. **Fix.** Use `alignas(T)`, construct with
placement new, store the returned pointer, call `destroy()` explicitly, and
test the counters.
:::

::: {.pitfall title="Pitfall 4 — Putting `std::function` in an interrupt path"}
**Root cause.** Type erasure stores a manager and an invoker, may allocate for a
large capture, and may register a destructor with `__cxa_atexit`. **Symptom.** A
callback works in `main()` and faults or allocates in an ISR; flash grows by the
manager and invoker for every signature. **Fix.** Use a `noexcept` function
pointer plus a `void*` context, or a fixed-capacity table of such pairs.
:::

### Chapter Summary

C++ does not have a single cost. It has features whose runtime support is zero
when the right subset is used, and features whose support is a vtable, an
unwind table, a heap allocation, or an `atexit` chain. The PT-32 paid for all
four while using none on the hot path. The fix made the register address a
template argument, the policy a stateless type, the table a `consteval` sorted
array, and the lifetime explicit.

The invariant is testable at three levels. The host test checks compile-time
addresses, one access per policy call, sortedness, search boundaries, alignment,
and construction counts. The object file checks the absence of `_ZTV`, `_ZTI`,
`__cxa_*`, and `_Unwind_*`. The image checks the section budget against the
part. Those three checks are the evidence.

The techniques are not an argument against runtime polymorphism everywhere.
They make the cost explicit. A virtual call is reasonable when the application
needs a runtime-chosen implementation and the part has room for the table. On a
32 KiB node with a 4–20 mA loop, the table is the wrong purchase. The policy,
CRTP, compile-time table, and placement buffer are the cheaper alternatives,
and the audit proves which one the linker bought.

### Exercises

1. **Static image budget.** A build reports `.text = 26,496`, `.rodata =
   4,096`, `.ARM.exidx = 1,152`, `.gcc_except_table = 640`, `.data = 1,152`,
   `.bss = 2,560`, and a 1,024-byte stack reservation. Compute
   \(S_{\text{image}}\), \(S_{\text{flash}}\), and \(S_{\text{ram}}\). Does the
   image fit a 32 KiB flash / 8 KiB SRAM part? Then remove eight 28-byte
   vtables, 864 bytes of RTTI, and 1,792 bytes of exception metadata, and
   recompute. State every assumption about what is counted twice.

2. **Vtable and object layout.** An interface has `read()`, `write()`,
   `name()`, and a virtual destructor. The payload is one `u32`. Derive the
   vtable size, the object size, and the total vtable-plus-RTTI bytes for eight
   implementations, using the Itanium ABI layout described in this chapter.
   Then add a second polymorphic base with two virtual functions and derive the
   new object size and the number of this-adjustment thunks.

3. **Binary-search bound.** Prove that the lower-bound loop of `find_index()`
   performs at most \(\lfloor \log_2 N \rfloor + 1\) comparisons, and state the
   extra cost of the terminal equality gate. Compute the loop bound for
   \(N = 5\), \(N = 64\), and \(N = 1000\), and compare with a linear scan.
   Design the boundary test cases for the first entry, the last entry, a key
   below the first entry, a key above the last entry, and a duplicate key.
   Explain why the function returns \(N\) rather than \(-1\) for an absent key.

4. **Write-one-to-clear policy.** Design a `WriteOneToClear` policy for a
   status register whose bits clear when software writes one. Integrate it with
   `PolicyRegister`, show why `Field::set(1)` is the wrong operation, and show
   how the class rejects a read from a write-only view at compile time. Write
   the host-test plan, including the counters that prove no read occurs.

5. **Binary audit and lifetime bug.** An audit reports `_ZTV6Sensor`,
   `_ZTI6Sensor`, `__cxa_atexit`, `_Unwind_Resume`, and `operator new` in a
   driver image. For each symbol, name the source feature that most likely
   emitted it and the replacement from this chapter. Then consider a
   `PlacementBuffer` that computes `reinterpret_cast<T*>(storage_)` in `get()`
   after `emplace()`. Explain the lifetime rule that makes the pointer unsafe,
   the role of `std::launder`, and the two ways to fix the buffer.

### Connections

Chapter 1 established the linker-defined memory map and the FPU state every
C++ object depends on; this chapter turns that map into compile-time addresses
and access rules. Chapter 3 adds NVIC priority grouping and exception latency,
and its measurements assume no unwind metadata or heap allocation in the
handler path. Chapter 4's DMA descriptors use the same static-storage and
barrier discipline, and Chapter 5's timer fields use the `Register`/`Field`
pair. Chapter 7's scheduler uses fixed-capacity arrays and `Expected`-style
errors instead of a heap; Chapter 13's CAN filter tables use the sorted-table
pattern. Chapter 17's bootloader audit uses the `size`/`nm`/`readelf` method
from Lab 3. Appendix A maps the peripheral registers; Appendix C holds the
worked solutions.