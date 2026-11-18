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

# Run host tests for the Rev G board mapping
test-board:
    @tests/board/run_tests.sh

# Run host tests for Rev G LED behavior
test-led:
    @tests/led/run_tests.sh

# Build firmware and the control service table of contents
build: build-firmware build-toc

# Build firmware only
build-firmware: fetch-sdk patch-sdk check-sdk
    @board_dir_path="{{board_dir}}"; \
    case "$board_dir_path" in \
        /*) ;; \
        *) board_dir_path="$PWD/$board_dir_path" ;; \
    esac; \
    PATH="$PWD/{{sdk_dir}}/toolchain/linux_x86_64/bin:$PATH" QCC74x_SDK_BASE="$PWD/{{sdk_dir}}" BOARD_DIR="$board_dir_path" make CHIP={{chip}} BOARD={{board}} BOARD_DIR="$board_dir_path"

# Create the control service table of contents from the built firmware ELF
build-toc:
    @test -f build/build_out/camera_deck_firmware_{{chip}}.elf || (echo "Missing build/build_out/camera_deck_firmware_{{chip}}.elf; run 'just build-firmware' first" >&2; exit 1)
    @python3 scripts/create-control-service-toc.py "$PWD/{{sdk_dir}}/toolchain/linux_x86_64/bin/riscv64-unknown-elf-readelf" build/build_out/camera_deck_firmware_{{chip}}.elf build/build_out/control-service-toc.yaml

# Clean-build firmware with TX-only console output on connector UART2
build-uart2-console:
    @just clean
    @CAMERA_DECK_ENABLE_UART2_CONSOLE=1 just build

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
ci: test test-board test-led test-uart-link build
    @echo "CI checks completed."
