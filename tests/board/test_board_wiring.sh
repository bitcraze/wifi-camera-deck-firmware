#!/usr/bin/env sh
set -eu

python3 - <<'PY'
from pathlib import Path

board = Path("bsp/camera_deck/board.c").read_text()
board_h = Path("bsp/camera_deck/board.h").read_text()
runtime = Path("src/uartruntime/uartruntime.c").read_text()
transport = Path("src/uarttransport/uarttransport.c").read_text()
cmake = Path("CMakeLists.txt").read_text()


def function_body(source: str, name: str) -> str:
    marker = f"void {name}("
    start = source.index(marker)
    brace = source.index("{", start)
    depth = 0
    for index in range(brace, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[brace + 1:index]
    raise AssertionError(f"unterminated function {name}")


def flattened(text: str) -> str:
    return " ".join(text.split())


def require(fragment: str, text: str, label: str) -> None:
    if flattened(fragment) not in flattened(text):
        raise AssertionError(f"missing {fragment!r} in {label}")


def require_condition_stack(
    fragment: str,
    text: str,
    expected: list[tuple[str, str]],
    label: str,
) -> None:
    conditions: list[tuple[str, str]] = []
    matches: list[list[tuple[str, str]]] = []

    for line in text.splitlines():
        stripped = line.strip()
        if stripped.startswith("#ifndef "):
            conditions.append(("ifndef", stripped.removeprefix("#ifndef ").strip()))
        elif stripped.startswith("#ifdef "):
            conditions.append(("ifdef", stripped.removeprefix("#ifdef ").strip()))
        elif stripped.startswith("#if "):
            conditions.append(("if", stripped.removeprefix("#if ").strip()))
        elif stripped.startswith("#elif "):
            conditions[-1] = ("elif", stripped.removeprefix("#elif ").strip())
        elif stripped == "#else":
            condition_type, condition = conditions[-1]
            conditions[-1] = (f"else-{condition_type}", condition)
        elif stripped == "#endif":
            conditions.pop()
        elif fragment in stripped:
            matches.append(conditions.copy())

    if matches != [expected]:
        raise AssertionError(
            f"expected exactly one {fragment!r} in {label} under {expected}, got {matches}"
        )


# Each connector UART gets its own QCC UART function. The UART1 entries are
# only allowed here, behind the UART_SEL selection (checked further down).
control_gpio = function_body(board, "board_control_uart_gpio_init")
for pin, func in (
    ("CAMERA_DECK_CONNECTOR_UART2_TX_PIN", "GPIO_UART_FUNC_UART0_TX"),
    ("CAMERA_DECK_CONNECTOR_UART2_RX_PIN", "GPIO_UART_FUNC_UART0_RX"),
    ("CAMERA_DECK_CONNECTOR_UART1_TX_PIN", "GPIO_UART_FUNC_UART1_TX"),
    ("CAMERA_DECK_CONNECTOR_UART1_RX_PIN", "GPIO_UART_FUNC_UART1_RX"),
):
    require(
        f"qcc74x_gpio_uart_init(gpio, {pin}, {func});",
        control_gpio,
        "board_control_uart_gpio_init",
    )
clock_enable = function_body(board, "board_control_uart_clock_enable")

# UART_SEL is read at boot with a pull-down, so an undriven line selects UART2.
select = function_body(board, "board_control_uart_select")
require(
    "qcc74x_gpio_init(gpio, CAMERA_DECK_UART_SEL_PIN, GPIO_INPUT | GPIO_PULLDOWN",
    select,
    "board_control_uart_select",
)
require("board_control_uart_select();", function_body(board, "board_init"), "board_init")

board_i2c = function_body(board, "board_i2c0_gpio_init")
require(
    "qcc74x_gpio_init(gpio, CAMERA_DECK_CAMERA_I2C_SDA_PIN, GPIO_FUNC_I2C0",
    board_i2c,
    "board_i2c0_gpio_init",
)
require(
    "qcc74x_gpio_init(gpio, CAMERA_DECK_CAMERA_I2C_SCL_PIN, GPIO_FUNC_I2C0",
    board_i2c,
    "board_i2c0_gpio_init",
)

dvp_active = function_body(board, "board_dvp_gpio_init").split("#else", 1)[0]
require(
    "qcc74x_gpio_init(gpio, CAMERA_DECK_CAMERA_I2C_SCL_PIN, GPIO_FUNC_I2C0",
    dvp_active,
    "active board_dvp_gpio_init",
)
require(
    "qcc74x_gpio_init(gpio, CAMERA_DECK_CAMERA_I2C_SDA_PIN, GPIO_FUNC_I2C0",
    dvp_active,
    "active board_dvp_gpio_init",
)

require("board_control_uart_gpio_init();", runtime, "uartruntime_init")
require(
    ".device_name = board_control_uart()->device_name",
    runtime,
    "UART transport configuration",
)
require(
    "qcc74x_device_get_by_name(config->device_name)",
    transport,
    "uarttransport_init",
)

for label, body in {
    "board control UART GPIO": control_gpio,
    "board control UART select": select,
    "board I2C": board_i2c,
    "active DVP": dvp_active,
}.items():
    for forbidden in ("GPIO_PIN_0,", "GPIO_PIN_1,", "GPIO_PIN_20,", "GPIO_PIN_21,", "GPIO_PIN_22,"):
        if forbidden in body:
            raise AssertionError(f"{label} configures forbidden raw pin {forbidden}")

# No UART clock is enabled before UART_SEL has been sampled.
for name in ("peripheral_clock_init", "peripheral_clock_init_lp"):
    clocks = function_body(board, name)
    active_clocks = "\n".join(
        line for line in clocks.splitlines() if not line.strip().startswith("//")
    )
    for forbidden in (
        "PERIPHERAL_CLOCK_UART0_ENABLE",
        "PERIPHERAL_CLOCK_UART1_ENABLE",
        "GLB_CGEN_S1A_UART0, 1)",
        "GLB_CGEN_S1A_UART1, 1)",
    ):
        if forbidden in active_clocks:
            raise AssertionError(f"{name} enables a UART clock: {forbidden}")

# Connector UART1 (GPIO21/22) is the QCC ROM ISP UART. Outside the two
# selection-gated board functions, nothing may configure or clock it.
gated_board = board
for gated in (control_gpio, clock_enable):
    gated_board = gated_board.replace(gated, "")
active_board = "\n".join(
    line for line in gated_board.splitlines() if not line.strip().startswith("//")
)
for forbidden in (
    "GPIO_UART_FUNC_UART1_TX",
    "GPIO_UART_FUNC_UART1_RX",
    "PERIPHERAL_CLOCK_UART1_ENABLE();",
    "GLB_CGEN_S1A_UART1, 1)",
    "CAMERA_DECK_CONNECTOR_UART1_DEVICE_NAME",
    "console_init",
):
    if (forbidden in active_board or forbidden in runtime or
            forbidden in transport or forbidden in board_h):
        raise AssertionError(f"forbidden connector UART1 usage: {forbidden}")

require(
    "sdk_add_compile_definitions(-DCONFIG_DISABLE_CONSOLE=1)",
    cmake,
    "CMakeLists.txt",
)

for forbidden in (
    "board_uartx_gpio_init",
    'qcc74x_device_get_by_name("uart2")',
):
    if (forbidden in board or forbidden in runtime or forbidden in transport or
            forbidden in board_h):
        raise AssertionError(f"forbidden active mapping token: {forbidden}")
PY
