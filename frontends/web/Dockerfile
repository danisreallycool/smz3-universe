# Build environment for the SMZ3 Universe web port: Emscripten + Python with Pillow (asset scripts)
FROM emscripten/emsdk:latest
RUN apt-get update && apt-get install -y --no-install-recommends python3-pil zstd libsdl2-dev && rm -rf /var/lib/apt/lists/*
# Map Rando (core/maprando, Rust): the toolchain its rust-toolchain.toml pins, with std sources to rebuild std with atomics
ENV RUSTUP_HOME=/opt/rustup CARGO_HOME=/opt/cargo PATH=/opt/cargo/bin:$PATH
RUN curl -sSf https://sh.rustup.rs | sh -s -- -y --profile minimal --default-toolchain 1.90.0 \
 && rustup component add rust-src --toolchain 1.90.0 \
 && rustup target add wasm32-unknown-emscripten --toolchain 1.90.0 \
 && chmod -R a+rwX /opt/rustup /opt/cargo
