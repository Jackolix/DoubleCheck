# DoubleCheck web console

React + TypeScript + Tailwind CSS + shadcn/ui, built with Vite. The API client
in `src/api` is generated from [`../api/openapi.yaml`](../api/openapi.yaml).

```bash
npm ci
npm run dev      # http://localhost:5173, API proxied to http://localhost:8080
npm run build    # type-check, then build into ../server/internal/web/dist
```

| Path | Contents |
|---|---|
| `src/pages` | One file per console page |
| `src/components` | App shell, activity list, dialogs; `ui/` holds the shadcn/ui components |
| `src/lib` | Session, theme and formatting helpers |
| `src/index.css` | Design tokens (pine, brass, status colors) for light and dark themes |

See [Development](../docs/development.md).
