// SPDX-License-Identifier: GPL-3.0-or-later
fn main() {
    for path in ["backend", "include", "shared", "logo.png"] {
        println!("cargo:rerun-if-changed={path}");
    }
    let sndfile = pkg_config::Config::new()
        .cargo_metadata(false)
        .probe("sndfile")
        .unwrap_or_else(|e| panic!("Non-Stop-Pop needs libsndfile: {e}"));
    let mut build = cc::Build::new();
    build
        .cpp(true)
        .std("c++20")
        .pic(true)
        .include("backend")
        .include("include")
        .include("shared")
        .includes(&sndfile.include_paths)
        .flag("-fvisibility=hidden")
        .flag("-pthread")
        .warnings_into_errors(true)
        .file("backend/runtime.cpp")
        .file("backend/personal.cpp")
        .compile("radio_backend");
    // Emit the dynamic library after the static backend so link order also
    // works with toolchains that drop unused dynamic libraries.
    pkg_config::probe_library("sndfile").expect("libsndfile already checked");
}
