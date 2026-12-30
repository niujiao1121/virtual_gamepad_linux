# Virtual Gamepad Profile Reference Manual

[简体中文](profiles.md) · **English** · [Project home](../README.en.md)

**Application** Virtual Gamepad 0.5.0 · **Profile format** TOML profile schema v1 (`version = 1`)

This manual specifies the profile fields, input mapping rules and UDP payload formats. For a working profile, start with the [complete example in Chapter 6](#6-examples-and-validation). To implement a receiver specification, use the index below.

| Section | Reference |
|---|---|
| [1. File specification](#1-file-specification) | Paths, activation and required fields |
| [2. Output and transport](#2-output-and-transport) | Virtual device, IPv4, port and rate |
| [3. Variables and input mapping](#3-variables-and-input-mapping) | Input names, dead zones, actions and combinations |
| [4. Encoding formats](#4-encoding-formats) | Format selection, ASCII placeholders and field order |
| [5. Binary layouts and checksums](#5-binary-layouts-and-checksums) | Integer widths, byte order, sequence and checksum coverage |
| [6. Examples and validation](#6-examples-and-validation) | Complete TOML, replacement sections and expected packets |
| [7. Diagnostics](#7-diagnostics) | Load, encoding and transmission errors |

## 1. File specification

### 1.1 Storage and activation

| Platform | Configuration directory |
|---|---|
| Linux | `$XDG_CONFIG_HOME/virtual_gamepad_linux`, default `~/.config/virtual_gamepad_linux` |
| Windows | `%APPDATA%\virtual-gamepad` |

**Profiles** lists `.toml` files in the `profiles/` subdirectory and also accepts absolute paths. At startup the application reads `active.toml` from the configuration directory. Transmission always starts in standby.

| Operation | File and runtime effects |
|---|---|
| **Load** | After validation, stops the current sender and loads the file as a draft. Reload after external edits |
| **Save / Save as** | Writes the profile file. Saving regenerates TOML. Use a new filename to preserve the original comments |
| **Apply / OK** | Writes `active.toml` and enters standby. OK also closes settings |
| **Apply & Start** | Applies the profile and starts UDP transmission. Requires `network = true` |
| **Stop** | Stops transmission without a final zero frame. The receiver must detect timeouts |

### 1.2 Root fields and tables

Files use UTF-8 and have a size limit of 256 KiB. Keys are case-sensitive. Unknown fields fail validation. Place root fields before the first table. Dotted names indicate the containing table. For example, `transport.port` denotes `port` under `[transport]`.

| Field or table | Type | Required | Constraint or behavior if omitted |
|---|---|---|---|
| `name` | String | Yes | 1–128 bytes, excluding NUL |
| `version` | Integer | Yes | Must be `1`, the profile schema version |
| `[output]` | Table | No | Defaults to virtual device only |
| `[transport]` | Table | Yes | Required even when network output is disabled |
| `[variables]` | Table | No | Initial values. Other mapping targets start at 0 |
| `[mapping.<input>]` | Table | No | At most one rule per input |
| `[encoding]` | Table | Yes | Specifies the encoding and payload layout |

## 2. Output and transport

The entire `[output]` table is optional. When present, both switches are required. They operate independently and may both be enabled or disabled.

| Field | Type | Allowed values | Meaning |
|---|---|---|---|
| `output.virtual_gamepad` | Boolean | `true` / `false` | Enable the system virtual controller |
| `output.network` | Boolean | `true` / `false` | Allow UDP transmission |
| `transport.protocol` | String | `"udp"` | Transport protocol |
| `transport.host` | String | Dotted-decimal IPv4 | Destination. Each octet is 0–255. No extra leading zeroes, hostnames or IPv6 |
| `transport.port` | Integer | 1–65535 | Destination port |
| `transport.frequency` | Integer | 1–500 | Target send rate in Hz |

All four `[transport]` fields are required. New profiles prefill `127.0.0.1:9000` at 50 Hz. Each frame occupies one UDP datagram. TX counts successful local socket writes and cannot confirm delivery.

## 3. Variables and input mapping

### 3.1 Variables and input identifiers

Each key in `[variables]` defines a numeric initial value. A mapping writes its result to the variable named by `target`. The encoder reads that variable by name. For example, `target = "x"` under `[mapping.LX]` binds the horizontal left-stick axis to `x`, available as `{x}` in ASCII templates.

Variable names must match `[A-Za-z_][A-Za-z0-9_]{0,47}`. Initial values and mapping parameters must be finite and have absolute values no greater than `1e12`.

| Input | Names | Values |
|---|---|---|
| Sticks | `LX LY RX RY` | −1 to 1, positive right and up |
| Triggers | `LT RT` | 0 to 1 as axes. As buttons they activate at 0.5 or higher |
| Buttons | `A B X Y LB RB LS RS BACK START GUIDE` | Pressed or released |
| D-pad | `DPAD_UP DPAD_DOWN DPAD_LEFT DPAD_RIGHT` | Four independent buttons |

### 3.2 Mapping fields

| Field | Type | Applies to | Default or constraint |
|---|---|---|---|
| `target` | String | All | Required variable name |
| `action` | String | All | Defaults to `axis`. Buttons require an explicit action |
| `scale` | Number | `axis` | Default 1. Negative values reverse direction |
| `deadzone` | Number | `axis` | Default 0, `0 ≤ deadzone < 1` |
| `value` | Number | Buttons and combinations | See Section 3.3 |
| `min` / `max` | Number | All | Optional independent bounds. If both are present, `min ≤ max` |

An axis produces 0 when its absolute input is below `deadzone`. At or above the threshold, the result is the input multiplied by `scale`. The remaining range is not rescaled. Each rule applies its own bounds when writing the result.

### 3.3 Button actions and conflicts

| `action` | When the value changes | `value` |
|---|---|---|
| `hold` | Outputs the specified value while held and 0 on release | Defaults to 1 |
| `toggle` | Each press switches between 0 and the specified value | Defaults to 1 |
| `set` | A single press assigns the value and release retains it. A held combination keeps assigning it | Required |
| `increment` | Adds once per press without repeating while held. Use a negative number to subtract | Required |

- Quote the combination name and join buttons with `+`. Single buttons run before combinations. File order does not determine priority.
- Define each input once. `LB+RB` and `RB+LB` count as the same combination. Each trigger can have only one individual mapping.
- `set`, `increment` and `toggle` can share a target. Each `axis` or `hold` rule needs its own target. Limits apply only to the rule that specifies `min` or `max`.

## 4. Encoding formats

### 4.1 Encoding types and template requirements

`encoding.type` is a required string. All formats except `struct` use the string field `encoding.template`. The template or struct editor content is limited to 4096 bytes.

| Encoding | `template` requirement |
|---|---|
| `ascii` | Required, nonempty ASCII text without NUL |
| `csv`, `tsv`, `kv`, `json`, `msgpack`, `cbor` | Optional list of variables in transmission order |
| `binary`, `hex`, `base64` | Required layout with at least one data field |
| `struct` | Omit `template` and use the section tables in Chapter 5 |

The following examples use `x = 0.5` and `y = -1`. After selecting a format in **Mapping → Format**, enter ordinary templates without the enclosing TOML quotes. The preview displays raw binary packets in hexadecimal.

| Receiver expects | `type` | Template contents | Wire payload |
|---|---|---|---|
| Custom text | `ascii` | `X={x:+.2f} Y={y:d}` | `X=+0.50 Y=-1` |
| Comma-separated values | `csv` | `x y` | `0.5,-1` |
| Tab-separated values | `tsv` | `x y` | `0.5`, one tab, then `-1` |
| Key-value pairs | `kv` | `x y` | `x=0.5 y=-1` |
| JSON object | `json` | `x y` | `{"x":0.5,"y":-1}` |
| Binary map | `msgpack` or `cbor` | `x y` | String keys and double-precision values |
| Fixed fields | `binary` | `le u8:0xAA i16:y` | 3 bytes, displayed as `AA FF FF` |
| Hexadecimal text | `hex` | `le u8:0xAA i16:y` | 6 characters, `AAFFFF` |
| Base64 text | `base64` | `le u8:0xAA i16:y` | 4 characters, `qv//` |
| Sections with headers, lengths or checksums | `struct` | Section tables | See Chapter 5 |

### 4.2 ASCII placeholders

| Syntax | Rule | `x = 0.5` |
|---|---|---|
| `{x}` | General numeric format, up to 12 significant digits | `0.5` |
| `{x:d}` | Nearest integer, ties away from zero | `1` |
| `{x:.3f}` | Fixed precision, 0–9 decimal places | `0.500` |
| `{x:+.2f}` | Explicit positive sign. `+` also applies to `d` | `+0.50` |
| `{{` / `}}` | Literal braces | `{` / `}` |

The encoder appends neither a newline nor a NUL byte. For a trailing newline, use `\n` before the closing double quote of the TOML string.

### 4.3 Field lists

**Field lists** apply to CSV, TSV, KV, JSON, MessagePack and CBOR. Separate 1–512 unique variable names with whitespace. Omitting the template or leaving it blank sends all variables in lexicographic order. List fields explicitly when column order matters. CSV and TSV omit column headers.

## 5. Binary layouts and checksums

### 5.1 Section tables for `struct`

Each section defines an ordered set of tightly packed fields. Sections follow the order `header → payload → footer` without implicit alignment. The total packet length must not exceed 4096 bytes.

| Field | Type | Requirement |
|---|---|---|
| `encoding.endian` | String | Optional, defaults to `"little"`. Also accepts `"big"` |
| `encoding.size` | Integer | Optional. Must equal the byte count of all sections combined |
| `encoding.header` / `encoding.footer` | Table | Optional header and footer |
| `encoding.payload` | Table | Required payload |
| `format` | String | Required in every section. Defines field types in order |
| `values` | Array | Required in every section. One entry per nonpadding field after expansion |

A leading `<`, `>` or `!` in `format` selects little-endian, big-endian or network byte order for that section only.

| `format` | Bytes | Meaning |
|---|---|---|
| `b B` | 1 | Signed and unsigned integers |
| `h H` | 2 | Signed and unsigned integers |
| `i I` or `l L` | 4 | Signed and unsigned integers |
| `f d` | 4, 8 | Single- and double-precision floats |
| `x` | 1 | Zero padding, consumes no entry in `values` |
| `4h` | 8 | Four repetitions of `h`, consuming four values |

This fixed-width subset of Python's `struct` format runs inside the app without Python, implicit alignment or script execution. In `values`, write numeric constants directly. Quote variable names and the special fields below.

- `"sequence"` is reserved. Use an unsigned integer. It starts at 0, increments per packet and wraps at the field width. The preview creates a fresh encoder and always starts at 0.
- `"length(payload)"` writes the section length in bytes, including padding, to an unsigned integer.
- `"sum16(payload)"` checksums the section's raw bytes. Lengths and checksums can reference any defined header, payload or footer. Only one checksum is allowed per packet. It cannot cover its own section.

### 5.2 Linear layouts for `binary`, `hex` and `base64`

A layout contains whitespace-separated tokens. Fields are appended in declaration order, starting at byte offset 0.

| Syntax | Meaning |
|---|---|
| `le` / `be` | Set byte order for subsequent fields. Default is little-endian |
| `type:value` | A variable name, decimal constant or hexadecimal integer prefixed with `0x` |
| `type:@seq` | Unsigned counter with the same semantics as `sequence` |
| `algorithm:offset:count` | Checksum over `count` consecutive bytes from the given offset. Count must be positive |

| Type | Bytes | Range or representation |
|---|---|---|
| `i8` / `u8` | 1 | −128 … 127 / 0 … 255 |
| `i16` / `u16` | 2 | −32768 … 32767 / 0 … 65535 |
| `i32` / `u32` | 4 | −2147483648 … 2147483647 / 0 … 4294967295 |
| `f32` / `f64` | 4 / 8 | IEEE 754 single / double precision |

Integer conversion rounds to the nearest value with ties away from zero. Out-of-range values fail encoding. Use `scale`, `min` and `max` to constrain values during mapping.

### 5.3 Checksums

Each packet allows one checksum at most. Its range must stay inside the packet and exclude the checksum field. The result uses the field's byte order. Conversion to `hex` or `base64` text occurs after checksum calculation.

| Algorithm | Struct field | Calculation |
|---|---|---|
| `sum8` / `sum16` | `B` / `H` | Sum the bytes and keep the low 8 or 16 bits |
| `xor8` | `B` | XOR the bytes |
| `modbus` | `H` | CRC-16/MODBUS |
| `crc32` | `I` or `L` | CRC-32/ISO-HDLC |

## 6. Examples and validation

### 6.1 Complete file `joystick.toml`

This UDP-only profile sends both left-stick axes and the A button state to local port 9000 at 50 Hz. Save the following complete file in UTF-8.

```toml
name = "Joystick"
version = 1

[output]
virtual_gamepad = false
network = true

[transport]
protocol = "udp"
host = "127.0.0.1"
port = 9000
frequency = 50

[mapping.LX]
target = "x"
deadzone = 0.05

[mapping.LY]
target = "y"

[mapping.A]
target = "pressed"
action = "hold"

[encoding]
type = "ascii"
template = "JOY {x:+.2f} {y:+.2f} {pressed:d}"
```

1. Click the gamepad window's title bar and press **F8**. In **Profiles**, paste the absolute path to the file and click **Load**.
2. Open **Mapping → Test input (preview only)**. Click **Neutral**, then adjust the sliders as shown below. These changes affect only the preview.
3. In **General**, check **Network output**, the destination IPv4 address, port and rate. If the receiver runs on another machine, replace `127.0.0.1` with that machine's IPv4 address.
4. Click **Apply & Start** to send. Press **F8** again to inspect **General → Last packet**. Click **Stop** to end transmission.

| Input | Expected packet |
|---|---|
| All axes neutral | `JOY +0.00 +0.00 0` |
| Only LX at 0.03, inside the dead zone | `JOY +0.00 +0.00 0` |
| LX at 0.50 and LY at −1.00 | `JOY +0.50 -1.00 0` |
| Same axis values with A held during live transmission | `JOY +0.50 -1.00 1` |

Preview sliders simulate axes only. The final row requires a live button press. Each example below starts independently from the original file in Section 6.1.

### 6.2 Axis inversion and quantization

Replace the `[mapping.LY]` table and change `{y:+.2f}` to `{y:d}` in the ASCII template. An input of `LY = 0.5` produces `-500`.

```toml
[mapping.LY]
target = "y"
scale = -1000
deadzone = 0.05
min = -1000
max = 1000
```

### 6.3 Gear selection and reset

Append these tables and change the original `template` value to `"JOY {x:+.2f} {y:+.2f} {pressed:d} {gear:d}"`. The gear starts at 1. RB increments and LB decrements within 0–3. Holding LB and RB together resets the gear to 1.

```toml
[variables]
gear = 1

[mapping.RB]
target = "gear"
action = "increment"
value = 1
max = 3

[mapping.LB]
target = "gear"
action = "increment"
value = -1
min = 0

[mapping."LB+RB"]
target = "gear"
action = "set"
value = 1
```

### 6.4 Section encoding and expected bytes

Replace the entire `[encoding]` table in Section 6.1 with the following block. The payload contains only `x` and `y`.

```toml
[encoding]
type = "struct"
endian = "little"
size = 15

[encoding.header]
format = "BHH"
values = [0xAA, "length(payload)", "sequence"]

[encoding.payload]
format = "2f"
values = ["x", "y"]

[encoding.footer]
format = "H"
values = ["sum16(payload)"]
```

In the **Mapping → Format → struct** editor, omit the first two lines, `[encoding]` and `type = "struct"`. Keep `endian` and `size`, and shorten the table names to `[header]`, `[payload]` and `[footer]`. In a complete file, keep the `encoding.` prefix.

With `x = 0.5` and `y = -1`, the first packet should contain **15 bytes**. Offsets start at 0.

```text
AA 08 00 00 00 00 00 00 3F 00 00 80 BF 7E 01
```

| Offset | Bytes | Field |
|---|---|---|
| 0 | `AA` | Fixed marker |
| 1–2 | `08 00` | Payload length of two 4-byte floats |
| 3–4 | `00 00` | First sequence number |
| 5–8 | `00 00 00 3F` | x |
| 9–12 | `00 00 80 BF` | y |
| 13–14 | `7E 01` | Payload byte sum of `0x017E`, written in little-endian order |

### 6.5 Equivalent linear layout

Replace the `[encoding]` table in Section 6.1 with this block. For the same input, the output matches Section 6.4 byte for byte. `u16:8` writes a fixed payload length and `sum16:5:8` covers offsets 5–12. Update the length and checksum range after changing the layout.

```toml
[encoding]
type = "binary"
template = "le u8:0xAA u16:8 u16:@seq f32:x f32:y sum16:5:8"
```

## 7. Diagnostics

Loading validates the file structure, mapping rules and encoded neutral state. Also test the extremes of each axis and the values produced by button actions.

| Symptom or error | What to check |
|---|---|
| `TOML line …` | Inspect quotes, commas and duplicate tables near that line. Load complete files in Profiles and edit format snippets in Mapping |
| `Unknown variable` | Match the name to a `target` or an entry under `[variables]`. In the example, `LX` is the input and `x` is the variable to encode |
| `Conflicting outputs` | Look for other rules writing to a target owned by an `axis` or `hold` rule |
| `values count does not match format` | Expand repetitions, skip padding `x` and supply one value for each remaining field |
| `Struct size mismatch` | Compare the calculated length in the error with field widths, repetitions and padding |
| Neutral works but full travel causes `Out of range` | Preview both extremes. Check signedness and adjust `scale`, `min` or `max` |
| TX increases but the receiver sees nothing | Check the listening IPv4 address, UDP port and firewall. Verify whether the receiver expects raw bytes or hexadecimal text |
| Transmission stops after rapid presses | More than 32 pending button changes stop the sender. Check the rate and error message |
