# Klattara on NixOS and Sona Linux.
#
#   nix-build -E 'with import <nixpkgs> { }; callPackage ./package.nix { }'
#
# What it installs:
#   bin/klattara               the command: speaks, and writes WAV files
#   bin/sd_klattara            a Speech Dispatcher module (nix/), which stays
#                              loaded and so starts sooner than the generic one
#   bin/klattara-voice-setup   adds the voices to your own Speech Dispatcher
#   bin/klattara-settings      the engine's own settings
#   lib/libklattara.so, include/klattara.h   the library
# nixos-module.nix adds the voices for everybody on a computer.
{ lib, stdenv, rustPlatform, python3, coreutils }:

rustPlatform.buildRustPackage {
  pname = "klattara";
  version = (lib.importTOML ./src/plat/linux/Cargo.toml).package.version;
  src = lib.cleanSource ./.;
  cargoLock.lockFile = ./Cargo.lock;

  nativeBuildInputs = [ python3 ];
  cargoBuildFlags = [ "-p" "klattara-linux" "-p" "klattara-windows" ];
  cargoTestFlags = [ "-p" "klattara" "-p" "klattara-linux" "-p" "klattara-windows" ];

  postBuild = ''
    so=$(find target -name libklattara.so -path '*release*' | head -1)
    $CC -std=gnu11 -O2 -Wall -Wextra -Inix -Isrc/plat/windows -o sd_klattara \
      nix/sd_engine.c nix/adapter.c -L"$(dirname "$so")" -lklattara -Wl,-rpath,$out/lib -lpthread -lm
  '';

  postCheck = ''
    LD_LIBRARY_PATH=$(dirname "$(find target -name libklattara.so -path '*release*' | head -1)") \
      python3 nix/test_module.py ./sd_klattara
  '';

  postInstall = ''
    install -Dm755 sd_klattara $out/bin/sd_klattara
    test -e $out/lib/libklattara.so
    mkdir -p $out/libexec/speech-dispatcher-modules
    ln -s $out/bin/sd_klattara $out/libexec/speech-dispatcher-modules/sd_klattara
    install -Dm644 nix/klattara.conf $out/etc/speech-dispatcher/modules/klattara.conf
    install -Dm644 src/plat/windows/klattara.h $out/include/klattara.h
    install -Dm644 LICENSE THIRD-PARTY-NOTICES.txt -t $out/share/doc/klattara
    for f in voice-setup settings; do
      substitute nix/$f.sh $out/bin/klattara-$f \
        --subst-var-by shell ${stdenv.shell} --subst-var out \
        --subst-var-by coreutils ${coreutils} --subst-var-by module klattara \
        --subst-var-by command klattara --subst-var-by title "Klattara"
      chmod 755 $out/bin/klattara-$f
    done
    mkdir -p $out/share/applications
    substitute nix/voice-setup.desktop $out/share/applications/klattara-voice-setup.desktop \
      --subst-var-by command klattara --subst-var-by title "Klattara"
  '';

  # the installed module must find the installed library
  doInstallCheck = true;
  installCheckPhase = ''
    env -u LD_LIBRARY_PATH $out/bin/sd_klattara --voices
  '';

  passthru.speechdModules = [ "klattara" ];

  meta = {
    description = "Formant speech synthesizer for American English, with a Speech Dispatcher module";
    homepage = "https://github.com/joshknnd1982/Klattara";
    license = lib.licenses.mit;
    platforms = [ "x86_64-linux" ];
    mainProgram = "klattara";
  };
}
