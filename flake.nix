{
  description = "wayshowkey - show your key presses on screen";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    flake-utils.url = "github:numtide/flake-utils";
  };

  outputs =
    {
      self,
      nixpkgs,
      flake-utils,
    }:
    flake-utils.lib.eachDefaultSystem (
      system:
      let
        pkgs = nixpkgs.legacyPackages.${system};
      in
      {
        packages.default = pkgs.stdenv.mkDerivation {
          pname = "wayshowkey";
          version = "0.1.1";

          src = ./.;

          strictDeps = true;

          nativeBuildInputs = with pkgs; [
            meson
            pkg-config
            wayland-scanner
            ninja
          ];

          buildInputs = with pkgs; [
            cairo
            libinput
            pango
            wayland
            wayland-protocols
            udev
            libxkbcommon
          ];

          meta = with pkgs.lib; {
            description = "Displays keys being pressed on a Wayland session";
            longDescription = ''
              Displays keypresses on screen on supported Wayland compositors
              (requires wlr_layer_shell_v1 support).
              Note: this tool requires root permissions to read input events,
              but these permissions are dropped after startup. The NixOS
              module exposed by this flake provides such a setuid binary
              (use `programs.wayshowkey.enable = true;`).
            '';
            homepage = "https://github.com/DreamMaoMao/wayshowkey";
            license = with licenses; [
              gpl3Only
              mit
            ];
            platforms = platforms.linux;
            mainProgram = "wayshowkey";
          };
        };

        devShells.default = pkgs.mkShell {
          inputsFrom = [ self.packages.${system}.default ];
          packages = with pkgs; [
            meson
            ninja
            pkg-config
          ];
        };

        # exposes module, not reccomended for use, see README for instructions
        nixosModules.default =
          {
            config,
            lib,
            pkgs,
            ...
          }:
          let
            cfg = config.programs.wayshowkey;
          in
          {
            options.programs.wayshowkey = {
              enable = lib.mkEnableOption "wayshowkey";
              package = lib.mkPackageOption pkgs "wayshowkey" {
                default = self.packages.${pkgs.system}.default;
              };
            };

            config = lib.mkIf cfg.enable {
              environment.systemPackages = [ cfg.package ];

              security.wrappers.wayshowkey = {
                setuid = true;
                owner = "root";
                group = "root";
                source = lib.getExe cfg.package;
              };
            };
          };
      }
    );
}
