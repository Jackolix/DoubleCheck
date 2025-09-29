# 2FA Admin Interface

Web interface for managing the 2FA credential provider system.

## Development

```bash
# Install dependencies
npm install

# Start development server
npm run dev

# Build for production
npm run build
```

## What it does

- Manage users and their 2FA settings
- Monitor Windows machines
- View authentication logs
- Create deployment tokens
- Help users set up TOTP

## Tech stack

- React + TypeScript
- Vite for building
- Ant Design for UI components
- Nginx for production hosting

## Files

- `src/pages/` - Main pages (Dashboard, Users, Machines, Settings)
- `src/components/` - Reusable UI components
- `src/services/api.ts` - Backend API calls
- `src/stores/` - App state management
- `nginx.conf` - Production web server config

## Development setup

The dev server runs on `http://localhost:5173` and proxies API calls to the backend.
