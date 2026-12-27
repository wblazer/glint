{
  description = "Glint · Wayland recording and live ink";
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  outputs = { self, nixpkgs }:
    let
      system = "x86_64-linux";
      pkgs = nixpkgs.legacyPackages.${system};
      inherit (pkgs) lib;
      blood = pkgs.stdenv.mkDerivation rec {
        pname = "blood";
        version = "0.0.19";
        src = pkgs.fetchurl {
          url = "https://github.com/anomalyco/blood/releases/download/v${version}/blood-${version}-linux-x86_64.tar.gz";
          hash = "sha256-HtnBoi8mpd4EkBoM0qxOXchvx03BFRIx0wzAH4ihucg=";
        };
        sourceRoot = ".";
        dontConfigure = true;
        dontBuild = true;
        dontStrip = true;
        nativeBuildInputs = [ pkgs.autoPatchelfHook ];
        installPhase = ''
          mkdir -p $out/bin
          cp -r blood blood-dev share $out/bin/
          install -Dm644 -t $out/share/doc/blood LICENSE THIRD-PARTY-NOTICES.md UNICODE-LICENSE.txt
        '';
      };
      std = pkgs.stdenv.mkDerivation {
        pname = "blood-std";
        inherit (blood) version;
        src = pkgs.fetchzip {
          url = "https://codeload.github.com/anomalyco/blood/tar.gz/refs/tags/v${blood.version}";
          extension = "tar.gz";
          hash = "sha256-fkkoHXXP4HP/PY4C1gzUXuVzPj5fdqMgUkXZyRf23iE=";
        };
        nativeBuildInputs = [ blood pkgs.clang ];
        dontFixup = true;
        buildCommand = ''
          export HOME=$TMPDIR BLOOD_CC=${pkgs.clang}/bin/clang
          cd $src
          blood build --std-store "$out"
        '';
      };
      plugins = with pkgs.gst_all_1; [
        gstreamer gst-plugins-base gst-plugins-good gst-plugins-ugly gst-libav
      ];
      runtime = with pkgs; [ wl-clipboard xdg-utils ];
      app = pkgs.stdenv.mkDerivation {
        pname = "glint";
        version = "0.1.0";
        src = ./.;
        nativeBuildInputs = with pkgs; [
          blood clang pkg-config wayland-scanner wrapGAppsHook3
        ];
        buildInputs = with pkgs; [
          gtk3 gtk-layer-shell wayland wayland-protocols libpulseaudio json-glib
        ] ++ plugins;
        BLOOD_STD_STORE = std;
        BLOOD_CC = "${pkgs.clang}/bin/clang";
        preBuild = ''
          export HOME="$TMPDIR"
        '';
        doCheck = true;
        installFlags = [ "PREFIX=$(out)" ];
        preFixup = ''
          gappsWrapperArgs+=(
            --prefix PATH : "${lib.makeBinPath runtime}"
            --prefix GST_PLUGIN_SYSTEM_PATH_1_0 : "${lib.makeSearchPath "lib/gstreamer-1.0" plugins}"
          )
        '';
        meta = {
          mainProgram = "glint";
          description = "A Wayland recorder with live ink";
          platforms = [ system ];
          license = lib.licenses.mit;
        };
      };
    in {
      packages.${system} = { default = app; glint = app; };
      checks.${system}.default = app;
      devShells.${system}.default = pkgs.mkShell {
        inputsFrom = [ app ];
        inherit (app) BLOOD_STD_STORE BLOOD_CC;
        packages = runtime ++ (with pkgs; [ grim wlrctl wtype ffmpeg pulseaudio ]);
        GST_PLUGIN_SYSTEM_PATH_1_0 = lib.makeSearchPath "lib/gstreamer-1.0" plugins;
      };
    };
}
