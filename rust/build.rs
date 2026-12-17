// Builds the C++ core with CMake and links it. Requirements: cmake, a C++20 compiler, pkg-config,
// freetype2, harfbuzz; on Linux also wayland-client, wayland-cursor, wayland-protocols, xkbcommon.
use std::{env, path::PathBuf, process::Command};

fn run(cmd: &mut Command) {
    let status = cmd.status().unwrap_or_else(|e| panic!("cannot run {cmd:?}: {e}"));
    assert!(status.success(), "{cmd:?} failed with {status}");
}

fn main() {
    let root = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let out = PathBuf::from(env::var("OUT_DIR").unwrap()).join("cmake");
    let target = env::var("CARGO_CFG_TARGET_OS").unwrap();
    for p in ["CMakeLists.txt", "src", "assets"] {
        println!("cargo:rerun-if-changed={}", root.join(p).display());
    }

    run(Command::new("cmake")
        .arg("-S").arg(&root)
        .arg("-B").arg(&out)
        .args(["-DCMAKE_BUILD_TYPE=Release", "-DM3_BUILD_EXAMPLES=OFF"]));
    let jobs = env::var("NUM_JOBS").unwrap_or_else(|_| "2".into());
    run(Command::new("cmake").arg("--build").arg(&out).args(["--target", "m3capi", "--parallel", &jobs]));

    println!("cargo:rustc-link-search=native={}", out.display());
    for lib in ["m3capi", "m3gui", "gfx"] {
        println!("cargo:rustc-link-lib=static={lib}");
    }
    let mut system = vec!["freetype2", "harfbuzz"];
    if target == "linux" {
        system.extend(["wayland-client", "wayland-cursor", "xkbcommon"]);
    }
    let flags = Command::new("pkg-config").arg("--libs").args(&system).output().expect("pkg-config");
    assert!(flags.status.success(), "pkg-config failed: missing development packages for {system:?}");
    for flag in String::from_utf8_lossy(&flags.stdout).split_whitespace() {
        if let Some(l) = flag.strip_prefix("-l") {
            println!("cargo:rustc-link-lib={l}");
        } else if let Some(p) = flag.strip_prefix("-L") {
            println!("cargo:rustc-link-search=native={p}");
        }
    }
    match target.as_str() {
        "windows" => {
            for l in ["user32", "gdi32", "imm32", "dwmapi", "shcore", "ole32", "shell32", "stdc++"] {
                println!("cargo:rustc-link-lib={l}");
            }
        }
        _ => println!("cargo:rustc-link-lib=stdc++"),
    }
}
