# Development

## Requirements

| Part | Needs |
|---|---|
| Server | Go 1.27+ |
| Web console | Node.js 24+ |
| Windows client | Visual Studio 2022 (C++ desktop workload), WiX 6 (`dotnet tool install --global wix --version 6.0.2`; WiX 7 requires accepting the OSMF EULA) |
| PostgreSQL tests | Docker (or any PostgreSQL 14+) |

## Run the server and console

```bash
# terminal 1: server on :8080 with a local SQLite database in ./data
cd server
go run ./cmd/doublecheck serve

# terminal 2: console with hot reload on :5173, API proxied to :8080
cd web
npm ci
npm run dev
```

Open <http://localhost:5173>. The setup token is in the server output and in
`server/data/setup-token.txt`.

To try multi-tenant mode locally:

```bash
docker run -d --name dc-pg -e POSTGRES_PASSWORD=dev -p 5432:5432 postgres:17-alpine
export DOUBLECHECK_MODE=multi
export DOUBLECHECK_DATABASE_URL="postgres://postgres:dev@localhost:5432/postgres?sslmode=disable"
export DOUBLECHECK_MASTER_KEY=$(go run ./cmd/doublecheck keygen)
export DOUBLECHECK_BASE_DOMAIN=localhost      # optional: tenants also at http://<slug>.localhost:8080
go run ./cmd/doublecheck serve
```

## Changing the API

1. Edit `api/openapi.yaml`.
2. Regenerate the server code: `cd server && go generate ./...`
3. Regenerate the web client: `cd web && npm run gen:api` (also part of `npm run build`).
4. Implement the new operation in `server/internal/httpapi`; the compiler lists
   missing methods of `api.StrictServerInterface`.

Every operation must declare `security` (use `[]` for public endpoints); the
server refuses to start otherwise.

IDs are UUIDs. Declare `format: uuid` on an ID that a request carries (in the
path or the body) and that ends up in a query: PostgreSQL's ID columns are
`UUID` and fail the query for anything else (a 500), where SQLite's are `TEXT`
and find no row. With the format, the value is rejected before it reaches the
database: a malformed ID in the path is answered with 404 like an unknown one,
one in the body with 400. `TestMalformedIDs` lists every operation with an ID
in its path.

## Tests

```bash
cd server
go test ./...                                   # SQLite
docker run -d --name dc-test-pg -e POSTGRES_PASSWORD=test -p 55432:5432 postgres:17-alpine
DOUBLECHECK_TEST_POSTGRES_URL="postgres://postgres:test@localhost:55432/postgres?sslmode=disable" go test ./...
```

The API tests (`internal/httpapi/*_test.go`) run full HTTP flows against both
databases with a controllable clock: setup, registration, enrollment,
verification, replay and lockout, offline grants, roles, CSRF, and tenant
isolation.

```bash
cd web
npm run build      # type-checks and builds into server/internal/web/dist
```

## Schema changes

Add a migration to **both** `server/internal/store/migrations/postgres` and
`.../sqlite` with the next number. Keep queries portable:

- `?` placeholders (rebound for PostgreSQL)
- no database-side time functions: pass times from Go
- case-insensitive matching through the `*_norm` columns, not `ILIKE`
- `LIKE ... ESCAPE '\'` for user-entered search text

## Website

The website is the homepage in `site/` plus a wiki made from `docs/`. The
wiki's sidebar is `docs/README.md`, so link every new page there.

```bash
python3 -m pip install -r scripts/requirements-site.txt
python3 scripts/build-site.py            # builds _site/, fails on broken links
python3 -m http.server 4173 -d _site     # http://localhost:4173
```

`.github/workflows/website.yml` builds it on pull requests and publishes it to
GitHub Pages from `main`.

## Third-party licenses

`THIRD_PARTY_NOTICES.txt` ships with the MSI, the container image and the
releases. Regenerate it after adding or updating dependencies:

```bash
(cd web && npm ci)
git submodule update --init
python3 scripts/third-party-notices.py
```

## Branches

- **`develop`:** all work goes here first, including Dependabot's pull requests.
  CI tests the components that changed since the last commit that passed
  (`scripts/changed-components.sh`). The release workflow publishes the image
  `ghcr.io/jackolix/doublecheck:develop` when the server, the web console or the
  API changed. The client MSI is an artifact of the last CI run that built the
  client. Use both only on test servers and test machines. To test everything,
  run `gh workflow run ci.yml --ref develop`.
- **`main`:** what was tested on `develop`. Releases are tagged here.

Move `develop` to `main` when CI and the image build passed and the changes were
tried out. A change to the client, the installer or the updater also needs a
test on a real Windows machine: install, sign in, upgrade from the latest
release. `main` gets exactly the commits that were tested:

```bash
git fetch origin
git push origin origin/develop:main
```

If that is refused because `main` has commits of its own, merge `main` into
`develop` and test again.

## Releases

The server contains the Windows client, and machines only install a client that
is signed with a key in `RegisterUI/Updater/update-keys.pem`:

1. Push the tag `vX.Y.Z` on `main`. GitHub builds the MSI, signs it and makes a draft
   release.
2. Write the release notes into the draft and publish it. GitHub then builds the
   container image and the server programs with the signed MSI in them. Images
   built from a branch contain no client.

Create a key once with `scripts/new-update-key.sh FILE` and commit the changed
`update-keys.pem`. On GitHub, the key is the secret `UPDATE_KEY` of the
environment `release`, which only tags `v*` can use. This asks for the key's
passphrase and stores the key there:

```bash
key=$(openssl pkey -in FILE) && printf '%s\n' "$key" | gh secret set UPDATE_KEY --env release
```

Create a second key as a reserve and keep its file away from GitHub and from the
first one: machines only accept keys that were in the client they already have. If
the only key is lost, every machine needs an MSI installed by hand again. To
retire a key that may have been stolen, release a client without it, signed with
the other key.

To sign a client of your own build, use `scripts/sign-client.sh` and put
`DoubleCheck.msi`, `update.txt` and `update.sig` into
`server/internal/clientmsi/dist` before building the server.

## Building everything

```bash
docker build -t doublecheck .            # server + console image
```

The Windows client: see [Windows client internals](architecture/windows-client.md#building).

## Layout

```text
api/openapi.yaml            API contract
server/cmd/doublecheck      CLI, HTTP server, Windows service
server/internal/...         see docs/architecture/overview.md
web/src                     console: pages/, components/, api/, lib/
windows-credential-provider credential provider DLL
RegisterUI                  enrollment app
installer                   WiX MSI
deploy                      compose files
docs                        this documentation, and the wiki
site                        homepage and styles of the website
```
