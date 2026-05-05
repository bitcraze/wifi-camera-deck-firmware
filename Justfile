set dotenv-load := true

sdk_dir := "deps/QCCSDK-QCC74x"
sdk_ref := env_var_or_default("QCCSDK_REF", "2.0.97")
chip := env_var_or_default("CHIP", "qcc743")
board := env_var_or_default("BOARD", "qcc744dk")

# Show Owl firmware development commands
default:
    @echo "Owl firmware development commands"
    @echo
    @just --list

# Prepare this checkout for local development
init-project: fetch-sdk patch-sdk
    @echo "Owl firmware project initialized."

# Fetch the pinned upstream CodeLinaro QCCSDK into deps/
fetch-sdk:
    @scripts/fetch-sdk.sh

# Show the configured and checked-out SDK version
sdk-version:
    @echo "Configured SDK ref: {{sdk_ref}}"
    @if [ -d "{{sdk_dir}}/.git" ]; then git -C "{{sdk_dir}}" describe --tags --always --dirty; else echo "SDK not fetched: {{sdk_dir}}"; fi

# Apply Owl SDK patches, if any are present
patch-sdk:
    @if ls patches/qccsdk/*.patch >/dev/null 2>&1; then \
        echo "Applying SDK patches from patches/qccsdk"; \
        git -C "{{sdk_dir}}" am ../../patches/qccsdk/*.patch; \
    else \
        echo "No SDK patches to apply."; \
    fi

# Build firmware
build: fetch-sdk patch-sdk
    @PATH="$PWD/{{sdk_dir}}/toolchain/linux_x86_64/bin:$PATH" QCC74x_SDK_BASE="$PWD/{{sdk_dir}}" make CHIP={{chip}} BOARD={{board}}

# Remove local build outputs
clean:
    @rm -rf build
    @echo "Removed local build outputs."

# Remove build outputs and fetched dependencies
distclean: clean
    @rm -rf deps
    @echo "Removed fetched dependencies."

# Flash firmware to a board: just flash /dev/ttyUSB0
flash port: build
    @PATH="$PWD/{{sdk_dir}}/toolchain/linux_x86_64/bin:$PATH" QCC74x_SDK_BASE="$PWD/{{sdk_dir}}" make flash CHIP={{chip}} BOARD={{board}} COMX={{port}}

# Open a serial monitor: just monitor /dev/ttyUSB0
monitor port:
    @echo "Opening serial monitor on {{port}} at 2000000 baud."
    @python3 -m serial.tools.miniterm "{{port}}" 2000000

# Run lightweight repository checks
check:
    @scripts/check-project.sh

# CI entry point
ci: check
    @echo "CI checks completed."
