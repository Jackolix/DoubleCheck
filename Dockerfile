# DoubleCheck server: one binary with the web console embedded.
#
#   docker build -t doublecheck .
#   docker run -p 8080:8080 -v doublecheck-data:/data doublecheck
#
# The build stages run on the platform of the builder, and Go compiles for the
# target platform; emulating arm64 is many times slower.

# ---- web console ---------------------------------------------------------
FROM --platform=$BUILDPLATFORM node:24-alpine AS web
WORKDIR /src/web
COPY web/package.json web/package-lock.json ./
RUN npm ci --no-audit --no-fund
COPY api/ /src/api/
COPY web/ ./
# Writes the build to /src/server/internal/web/dist (embedded below).
RUN npm run build

# ---- server --------------------------------------------------------------
FROM --platform=$BUILDPLATFORM golang:1.27-alpine AS server
WORKDIR /src/server
COPY server/go.mod server/go.sum ./
RUN go mod download
COPY server/ ./
COPY --from=web /src/server/internal/web/dist ./internal/web/dist
ARG VERSION=dev
ARG TARGETOS TARGETARCH
RUN CGO_ENABLED=0 GOOS=$TARGETOS GOARCH=$TARGETARCH go build -trimpath \
      -ldflags "-s -w -X github.com/Jackolix/DoubleCheck/server/internal/app.Version=${VERSION}" \
      -o /out/doublecheck ./cmd/doublecheck \
 && mkdir -p /out/data

# ---- runtime -------------------------------------------------------------
FROM gcr.io/distroless/static-debian12:nonroot
COPY --from=server /out/doublecheck /usr/local/bin/doublecheck
COPY LICENSE THIRD_PARTY_NOTICES.txt /licenses/
COPY --from=server --chown=65532:65532 /out/data /data
ENV DOUBLECHECK_DATA_DIR=/data \
    DOUBLECHECK_LISTEN=:8080
VOLUME /data
EXPOSE 8080
USER nonroot:nonroot
HEALTHCHECK --interval=30s --timeout=5s --start-period=10s CMD ["/usr/local/bin/doublecheck", "healthcheck"]
ENTRYPOINT ["/usr/local/bin/doublecheck"]
CMD ["serve"]
