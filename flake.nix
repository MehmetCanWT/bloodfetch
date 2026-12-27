{
  description = "BloodFetch — fast, lightweight Linux system fetch written in Blood";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  };

  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" ];
      forAllSystems = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
    in
    {
      devShells = forAllSystems (pkgs: {
        default = pkgs.mkShell {
          buildInputs = with pkgs; [
            clang
            libpng
            libjpeg_turbo
            giflib
            libwebp
            ffmpeg
            playerctl
            curl
            fish
            zsh
          ];
        };
      });

      apps = forAllSystems (pkgs: {
        default = {
          type = "app";
          program = "${pkgs.writeShellScript "bloodfetch-run" ''
            exec ${pkgs.bash}/bin/bash ${./install.sh} --from-source "$@"
          ''}";
        };
      });
    };
}
