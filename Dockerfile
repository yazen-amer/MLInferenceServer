FROM ubuntu:24.04@sha256:168a88cc61bdd95c8f871e3903d4e0a525e340c2b28a70dadd6d1503ecc7c391 AS build
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
    g++ cmake ninja-build curl ca-certificates python3 clang-format libssl-dev \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /work
COPY dependencies.json tools/fetch_ort.py ./
RUN python3 fetch_ort.py dependencies.json /opt/onnxruntime
COPY CMakeLists.txt CMakePresets.json ./
COPY include ./include
COPY src ./src
COPY tests ./tests
ARG SANITIZE=OFF
RUN cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DORT_ROOT=/opt/onnxruntime -DMLSERVE_SANITIZE=${SANITIZE} \
    && cmake --build build --parallel 2

FROM build AS test
COPY tools ./tools
COPY benchmarks ./benchmarks
CMD ["ctest", "--test-dir", "build", "--output-on-failure"]

FROM ubuntu:24.04@sha256:168a88cc61bdd95c8f871e3903d4e0a525e340c2b28a70dadd6d1503ecc7c391 AS runtime
RUN apt-get update && apt-get install -y --no-install-recommends libstdc++6 ca-certificates libssl3t64 \
    && rm -rf /var/lib/apt/lists/* && useradd --uid 10001 --create-home app
COPY --from=build /opt/onnxruntime/lib /opt/onnxruntime/lib
COPY --from=build /opt/onnxruntime/LICENSE /opt/onnxruntime/ThirdPartyNotices.txt /usr/share/doc/onnxruntime/
COPY --from=build /work/build/mlserve /usr/local/bin/mlserve
COPY third_party /usr/share/doc/mlserve
ENV LD_LIBRARY_PATH=/opt/onnxruntime/lib
USER app
EXPOSE 8081
ENTRYPOINT ["mlserve"]
CMD ["--model", "/models/resnet18.onnx", "--host", "0.0.0.0", "--port", "8081"]
