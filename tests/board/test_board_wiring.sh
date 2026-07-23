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


uart1 = function_body(board, "board_connector_uart1_gpio_init")
require(
    "qcc74x_gpio_uart_init(gpio, CAMERA_DECK_CONNECTOR_UART1_TX_PIN, GPIO_UART_FUNC_UART1_TX);",
    uart1,
    "board_connector_uart1_gpio_init",
)
require(
    "qcc74x_gpio_uart_init(gpio, CAMERA_DECK_CONNECTOR_UART1_RX_PIN, GPIO_UART_FUNC_UART1_RX);",
    uart1,
    "board_connector_uart1_gpio_init",
)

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

console = function_body(board, "console_init")
require(
    "qcc74x_gpio_uart_init(gpio, CAMERA_DECK_CONNECTOR_UART2_TX_PIN, GPIO_UART_FUNC_UART0_TX);",
    console,
    "console_init",
)
require(
    "qcc74x_device_get_by_name(CAMERA_DECK_CONNECTOR_UART2_DEVICE_NAME)",
    console,
    "console_init",
)

require("board_connector_uart1_gpio_init();", runtime, "uartruntime_init")
require(
    ".device_name = CAMERA_DECK_CONTROL_UART_DEVICE",
    runtime,
    "UART transport configuration",
)
require(
    "qcc74x_device_get_by_name(config->device_name)",
    transport,
    "uarttransport_init",
)

for label, body in {
    "board connector UART1": uart1,
    "board I2C": board_i2c,
    "active DVP": dvp_active,
    "console": console,
}.items():
    for forbidden in ("GPIO_PIN_0,", "GPIO_PIN_1,", "GPIO_PIN_20,"):
        if forbidden in body:
            raise AssertionError(f"{label} configures forbidden raw pin {forbidden}")

require(
    "#ifndef CONFIG_DISABLE_CONSOLE PERIPHERAL_CLOCK_UART0_ENABLE(); #endif PERIPHERAL_CLOCK_UART1_ENABLE();",
    board,
    "peripheral_clock_init guard",
)

lp_clocks = function_body(board, "peripheral_clock_init_lp")
require_condition_stack(
    "GLB_CGEN_S1A_UART0",
    lp_clocks,
    [("ifndef", "CONFIG_DISABLE_CONSOLE")],
    "peripheral_clock_init_lp UART0 gate",
)
require_condition_stack(
    "GLB_CGEN_S1A_UART1",
    lp_clocks,
    [],
    "peripheral_clock_init_lp UART1 gate",
)

for function_name in ("board_recovery", "board_init"):
    require_condition_stack(
        "console_init();",
        function_body(board, function_name),
        [("ifndef", "CONFIG_DISABLE_CONSOLE")],
        f"{function_name} console call",
    )

require(
    "sdk_add_compile_definitions(-DCONFIG_DISABLE_CONSOLE=1)",
    cmake,
    "CMakeLists.txt",
)

for forbidden in (
    "board_uartx_gpio_init",
    "CAMERA_DECK_UART_SEL_PIN",
    "CAMERA_DECK_CONNECTOR_UART2_RX_PIN",
    'qcc74x_device_get_by_name("uart2")',
):
    if (forbidden in board or forbidden in runtime or forbidden in transport or
            forbidden in board_h):
        raise AssertionError(f"forbidden active mapping token: {forbidden}")
PY
