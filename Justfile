set dotenv-load := true

sdk_dir := "deps/QCCSDK-QCC74x"
sdk_ref := `cat config/qccsdk_version`
chip := env_var_or_default("CHIP", "qcc743")
board := env_var_or_default("BOARD", "camera_deck")
board_dir := env_var_or_default("BOARD_DIR", "bsp")

# Show Camera deck firmware development commands
default:
    @echo "Camera deck firmware development commands"
    @echo
    @just --list

# Prepare this checkout for local development
init-project: fetch-sdk patch-sdk python-sync
    @echo "Camera deck firmware project initialized."

# Fetch the pinned upstream CodeLinaro QCCSDK into deps/
fetch-sdk:
    @scripts/fetch-sdk.sh --version "{{sdk_ref}}"

# Show the configured and checked-out SDK version
sdk-version:
    @echo "Configured SDK ref: {{sdk_ref}}"
    @if [ -d "{{sdk_dir}}/.git" ]; then git -C "{{sdk_dir}}" describe --tags --always --dirty; else echo "SDK not fetched: {{sdk_dir}}"; fi

# Apply camera deck SDK patches, if any are present
patch-sdk:
    @scripts/apply-sdk-patches.sh --version "{{sdk_ref}}"

# Verify the SDK checkout has no local changes beyond project patches
check-sdk:
    @scripts/check-sdk-clean.sh

# Reset the SDK checkout to the configured ref and re-apply project patches
clean-sdk:
    @scripts/fetch-sdk.sh --version "{{sdk_ref}}" --force
    @scripts/apply-sdk-patches.sh --version "{{sdk_ref}}"

# Run repository checks
test:
    @tests/test_udp_registration.sh
    @tests/test_mdns_message.sh
    @tests/test_sdk_configuration.sh
    @tests/test_sdk_managed_state.sh

# Run host tests for the Camera Deck UART protocol core
test-uart-link:
    @tests/uart_link/run_tests.sh

# Run host tests for the WiFi scan list and link state
test-wifi:
    @tests/wifi/run_tests.sh

# Run host tests for the DHCP server messages and leases
test-dhcpserver:
    @tests/dhcpserver/run_tests.sh

# Run host tests for the network settings
test-network:
    @tests/network/run_tests.sh

# Run host tests for the Rev G board mapping
test-board:
    @tests/board/run_tests.sh

# Run host tests for Rev G LED behavior
test-led:
    @tests/led/run_tests.sh

# Build firmware and the API Service table of contents
build: build-firmware check-ram-code build-toc

# Build a debug image (printf output reaches the console) and the API Service table of contents
build-debug: build-firmware-debug check-ram-code build-toc

# Build debug firmware only
build-firmware-debug: (_build-firmware "1")

# Build firmware only
build-firmware: (_build-firmware "0")

# CAMERA_DECK_DEBUG selects a release (0) or debug (1) build, see CMakeLists.txt
_build-firmware debug: fetch-sdk patch-sdk check-sdk
    @board_dir_path="{{board_dir}}"; \
    case "$board_dir_path" in \
        /*) ;; \
        *) board_dir_path="$PWD/$board_dir_path" ;; \
    esac; \
    CAMERA_DECK_DEBUG={{debug}} PATH="$PWD/{{sdk_dir}}/toolchain/linux_x86_64/bin:$PATH" QCC74x_SDK_BASE="$PWD/{{sdk_dir}}" BOARD_DIR="$board_dir_path" make CHIP={{chip}} BOARD={{board}} BOARD_DIR="$board_dir_path"

# Check that the functions the linker script puts in RAM are in RAM
check-ram-code:
    @scripts/check-ram-code.sh "$PWD/{{sdk_dir}}/toolchain/linux_x86_64/bin/riscv64-unknown-elf-nm" {{board_dir}}/{{board}}/{{chip}}_flash.ld build/build_out/camera_deck_firmware_{{chip}}.elf

# Create the API Service table of contents from the built firmware ELF
build-toc:
    @test -f build/build_out/camera_deck_firmware_{{chip}}.elf || (echo "Missing build/build_out/camera_deck_firmware_{{chip}}.elf; run 'just build-firmware' first" >&2; exit 1)
    @python3 scripts/create-apiservice-toc.py "$PWD/{{sdk_dir}}/toolchain/linux_x86_64/bin/riscv64-unknown-elf-readelf" build/build_out/camera_deck_firmware_{{chip}}.elf build/build_out/apiservice-toc.yaml

# Remove local build outputs
clean:
    @rm -rf build
    @echo "Removed local build outputs."

# Remove build outputs and fetched dependencies
distclean: clean
    @rm -rf deps
    @echo "Removed fetched dependencies."

# Flash existing firmware image to a board: just flash /dev/ttyUSB0
flash port:
    @test -f build/build_out/camera_deck_firmware_{{chip}}.bin || (echo "Missing build/build_out/camera_deck_firmware_{{chip}}.bin; run 'just build' first" >&2; exit 1)
    @board_dir_path="{{board_dir}}"; \
    case "$board_dir_path" in \
        /*) ;; \
        *) board_dir_path="$PWD/$board_dir_path" ;; \
    esac; \
    PATH="$PWD/{{sdk_dir}}/toolchain/linux_x86_64/bin:$PATH" QCC74x_SDK_BASE="$PWD/{{sdk_dir}}" BOARD_DIR="$board_dir_path" make flash CHIP={{chip}} BOARD={{board}} BOARD_DIR="$board_dir_path" COMX={{port}}

# Bootload the deck via cfcli (either OTA via CR or via USB)
bootload:
    @test -f build/build_out/camera_deck_firmware_{{chip}}.bin || (echo "Missing build/build_out/camera_deck_firmware_{{chip}}.bin; run 'just build' first" >&2; exit 1)
    @cfcli bootload flash --bin bcCam:qcc=build/build_out/camera_deck_firmware_{{chip}}.bin

# Install/update Python tooling with uv
python-sync:
    @uv sync

# Open a serial monitor: just monitor /dev/ttyUSB0
monitor port: python-sync
    @echo "Opening serial monitor on {{port}} at 2000000 baud."
    @uv run python -m serial.tools.miniterm "{{port}}" 2000000

# CI entry point
ci: test test-board test-dhcpserver test-led test-network test-uart-link test-wifi build
    @echo "CI checks completed."
