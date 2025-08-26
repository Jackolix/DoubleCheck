# 2FA Server Deployment

How to deploy the 2FA server using Docker.

## Options

**Self-hosted** - All services in one container (easier)
**Cloud/scalable** - Separate containers (more scalable)

## Self-hosted deployment

Simple single-container setup:

```bash
git clone <repository>
cd custom-credential-provider
cp .env.example .env
# Edit .env with your passwords
docker-compose -f docker-compose.self-host.yml up -d
```

Access at `http://localhost`
## Configuration

Edit `.env` file:

```bash
# Required passwords
DB_PASSWORD=your-database-password
REDIS_PASSWORD=your-redis-password  
JWT_SECRET=your-jwt-secret-key-32-chars-minimum

# Optional
LOG_LEVEL=info
```

## Cloud deployment

For separate containers with SSL:

```bash
cp .env.example .env
# Add domain and email to .env:
# DOMAIN=your-domain.com
# ACME_EMAIL=admin@your-domain.com

docker-compose -f docker-compose.cloud.yml up -d
```

Access at `https://your-domain.com`

## Management

**Start/stop services:**
```bash
# Start
docker-compose -f docker-compose.self-host.yml up -d

# Stop
docker-compose -f docker-compose.self-host.yml down

# View logs
docker-compose logs -f app
```

**Database backup:**
```bash
docker exec enterprise-2fa-db pg_dump -U twofa_user enterprise_2fa > backup.sql
```

**Health check:**
```bash
curl http://localhost/health
```

## SSL setup

**Self-hosted with domain:**
```bash
# Get certificate
certbot certonly --standalone -d your-domain.com

# Add to .env
TLS_ENABLED=true
SSL_CERT_PATH=/etc/letsencrypt/live/your-domain.com/fullchain.pem
SSL_KEY_PATH=/etc/letsencrypt/live/your-domain.com/privkey.pem
```

**Cloud deployment:** SSL is automatic with Traefik when you set `DOMAIN` in .env

## Troubleshooting

**Container won't start:**
```bash
docker-compose logs app
```

**Database issues:**
```bash
docker exec enterprise-2fa-db pg_isready -U twofa_user
```

**API not responding:**
```bash
curl http://localhost/health
```

## Security notes

- Change all passwords in `.env`
- Use strong JWT secret (32+ characters)
- Enable SSL for production
- Regular database backups
- Keep containers updated