{
  description = "QMK development environment for NixOS";

  inputs = {
    nixpkgs.url = "github:nixos/nixpkgs";
  };

  outputs = { self, nixpkgs }: {
    devShells.x86_64-linux = let
      pkgs = import nixpkgs {
        system = "x86_64-linux";
        config.allowUnfree = true;
      };
    in {
      default = pkgs.mkShell {
        name = "qmk-env";

        buildInputs = with pkgs; [
          qmk  # QMK CLI
          python3  # Python for QMK scripting
          git  # Version control
          gnumake  # Make tool for compiling
          dfu-util  # DFU flashing utility
          avrdude  # AVR flashing utility (for ATmega controllers)
          dfu-programmer  # Alternative DFU flashing tool
          hidapi  # HID device support
          via  # VIA support (optional)
          vial  # Vial support (optional)
          wget  # For downloading dependencies
          mpremote  # MicroPython file transfer/REPL (uart_ping_pong.py test)
          python3.pkgs.pyserial  # used directly by list_serial_ports.py
          picotool
          pico-sdk  # Raspberry Pi Pico SDK
          gcc-arm-embedded  # ARM toolchain for RP2040 and STM32
          cmake  # CMake build tool

          arduino-cli  # To stick with the picobrics tutorial
          arduino-language-server  # LSP server for Neovim (bvim)
          clang-tools  # Provides clangd LSP for C/C++
          systemd  # Provides libudev.so.1 for picotool
          libusb1  # Provides libusb-1.0.so.0 for USB tools
          # udisks2  # DOES NOT WORK from the flake: this installs the udisksctl
          # *client* only. Mounting needs the root udisksd daemon on the system
          # D-Bus, which a devShell cannot provide (verified: no udisksd binary,
          # no D-Bus service file, no systemd unit on this Arch host). Hence
          # uploadmethod=picotool in sketch.yaml, which needs no mount at all.


            python3.pkgs.pip
            python3.pkgs.setuptools
            python3.pkgs.wheel
            # Common tools for serial access:
            minicom
            picocom
            screen
            # Terminal-native replacements for the MicroBlocks graph monitor
            # (Graphic_Monitor_Project.md). ttyplot = live scrolling chart,
            # gnuplot = saved PNG/SVG of a captured run.
            ttyplot
            gnuplot
        ];

        shellHook = ''
            export LD_LIBRARY_PATH="${pkgs.systemd}/lib:${pkgs.libusb1}/lib:$LD_LIBRARY_PATH"

            # Auto-initialize Arduino CLI configuration for Neovim (bvim) / arduino-language-server
            if [ ! -f "$HOME/.arduino15/arduino-cli.yaml" ]; then
              echo "[INFO] Initializing arduino-cli configuration for Neovim LSP..."
              arduino-cli config init --dest-dir "$HOME/.arduino15" 2>/dev/null || true
              arduino-cli config set board_manager.additional_urls https://github.com/earlephilhower/arduino-pico/releases/download/global/package_rp2040_index.json 2>/dev/null || true
            fi

            export ARDUINO_CLI_CONFIG_FILE="$HOME/.arduino15/arduino-cli.yaml"
            export ARDUINO_DIRECTORIES_DATA="$HOME/.arduino15"

            # Symlink compile_commands.json for clangd LSP if present in build/
            if [ -f "build/compile_commands.json" ] && [ ! -f "compile_commands.json" ]; then
              ln -sf build/compile_commands.json compile_commands.json
            fi

            echo "[INFO] Setting up Python virtual environment"
            if [ ! -d "env" ]; then
              echo "[INFO] Creating virtual environment in ./env"
              python -m venv env
            fi

            echo "[INFO] Activating virtual environment"
            source env/bin/activate

            if ! python -c "import pyboard" 2>/dev/null; then
              echo "[INFO] Installing pyboard.py"
              pip install pyboard 2>/dev/null || true
            fi

            echo "[READY] MicroPython Pico development environment ready!"
            echo "       - Use pyboard.py to run scripts on your Pico"
            echo "       - Serial tools available: minicom, picocom, screen"

          export PICO_SDK_PATH=${pkgs.pico-sdk}/lib/pico-sdk
          echo "QMK development environment loaded!"
          echo "Run 'qmk setup' if it's your first time."
        '';
      };
    };
  };
}

