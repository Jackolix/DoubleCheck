# Enterprise 2FA Deployment Guide

This document provides deployment options for the Enterprise 2FA solution, supporting both self-hosting and cloud deployments.

## Deployment Options

### 1. Self-Hosting (All-in-One) - Recommended for Small/Medium Deployments
Perfect for organizations that want a simple, single-container deployment.

### 2. Cloud/Scalable (Separate Services) - Recommended for Large Deployments
Best for high-availability, scalable deployments with separate services.

---

## Self-Hosting Deployment (All-in-One)

### Quick Start

#### Option A: Using Pre-built Images (Recommended)

1. **Download and Setup**
   ```bash
   # Pull the latest pre-built image
   docker pull ghcr.io/jackolix/custom-credential-provider/all-in-one:latest
   
   # Download compose file and environment template
   wget https://raw.githubusercontent.com/jackolix/custom-credential-provider/main/docker-compose.self-host.yml
   wget https://raw.githubusercontent.com/jackolix/custom-credential-provider/main/.env.example
   
   # Setup environment
   cp .env.example .env
   nano .env  # Edit with your configuration
   ```

2. **Deploy**
   ```bash
   # Start all services
   docker-compose -f docker-compose.self-host.yml up -d
   
   # Check status
   docker-compose -f docker-compose.self-host.yml ps
   ```

#### Option B: Build from Source

1. **Clone and Setup**
   ```bash
   git clone <repository>
   cd custom-credential-provider
   
   # Copy environment template
   cp .env.example .env
   
   # Edit .env with your configuration
   nano .env
   
   # Edit docker-compose.self-host.yml to use build instead of image
   # Comment out the image line and uncomment the build section
   ```

2. **Deploy**
   ```bash
   # Start all services (will build image first)
   docker-compose -f docker-compose.self-host.yml up -d
   
   # Check status
   docker-compose -f docker-compose.self-host.yml ps
   ```

3. **Access**
   - Web UI: http://localhost
   - API: http://localhost/api
   - Health Check: http://localhost/health

### Configuration

Edit `.env` file with your settings:

```bash
# Required: Set secure passwords
DB_PASSWORD=your-secure-database-password
REDIS_PASSWORD=your-secure-redis-password
JWT_SECRET=your-super-secret-jwt-key-at-least-32-characters-long

# Optional: Customize ports and settings
LOG_LEVEL=info
TLS_ENABLED=false
```

### Architecture

```
┌─────────────────────────────────────────────────────────┐
│                    Single Container                      │
│  ┌─────────────────┐    ┌─────────────────┐             │
│  │     Nginx       │    │   Go Backend    │             │
│  │  (Frontend +    │◄──►│    (API)        │             │
│  │   Reverse       │    │                 │             │
│  │    Proxy)       │    │                 │             │
│  └─────────────────┘    └─────────────────┘             │
└─────────────────────────────────────────────────────────┘
                            │
              ┌─────────────┼─────────────┐
              │             │             │
      ┌───────▼──────┐ ┌────▼─────┐ ┌─────▼──────┐
      │ PostgreSQL   │ │  Redis   │ │   Logs     │
      │ Database     │ │  Cache   │ │  Volume    │
      └──────────────┘ └──────────┘ └────────────┘
```

---

## Cloud/Scalable Deployment (Separate Services)

### Quick Start

1. **Setup Environment**
   ```bash
   # Copy and configure environment
   cp .env.example .env
   nano .env  # Add your domain, email, passwords
   ```

2. **Deploy**
   ```bash
   # Start all services
   docker-compose -f docker-compose.cloud.yml up -d
   
   # Check status
   docker-compose -f docker-compose.cloud.yml ps
   ```

3. **Access**
   - Web UI: https://your-domain.com
   - API: https://your-domain.com/api
   - Traefik Dashboard: http://your-server:8080

### Configuration

Additional settings for cloud deployment:

```bash
# Domain and SSL
DOMAIN=your-domain.com
ACME_EMAIL=admin@your-domain.com

# Database and cache (same as self-host)
DB_PASSWORD=your-secure-database-password
REDIS_PASSWORD=your-secure-redis-password
JWT_SECRET=your-super-secret-jwt-key
```

### Architecture

```
               ┌─────────────────┐
               │     Traefik     │
               │ (Load Balancer) │
               │   + SSL/TLS     │
               └────────┬────────┘
                        │
               ┌────────┼────────┐
               │                 │
    ┌──────────▼─────────┐ ┌─────▼────────┐
    │   React Frontend   │ │ Go Backend   │
    │     (Nginx)        │ │    (API)     │
    └────────────────────┘ └──────────────┘
                                 │
                   ┌─────────────┼─────────────┐
                   │             │             │
           ┌───────▼──────┐ ┌────▼─────┐ ┌─────▼──────┐
           │ PostgreSQL   │ │  Redis   │ │   Logs     │
           │ Database     │ │  Cache   │ │  Volume    │
           └──────────────┘ └──────────┘ └────────────┘
```

---

## Management Commands

### Self-Hosting Commands

```bash
# Start services
docker-compose -f docker-compose.self-host.yml up -d

# Stop services
docker-compose -f docker-compose.self-host.yml down

# View logs
docker-compose -f docker-compose.self-host.yml logs -f app

# Update application (using pre-built images)
docker-compose -f docker-compose.self-host.yml pull
docker-compose -f docker-compose.self-host.yml up -d --force-recreate

# Update application (when building from source)
docker-compose -f docker-compose.self-host.yml build --no-cache
docker-compose -f docker-compose.self-host.yml up -d --force-recreate

# Backup database
docker exec enterprise-2fa-db pg_dump -U twofa_user enterprise_2fa > backup.sql

# Restore database
docker exec -i enterprise-2fa-db psql -U twofa_user enterprise_2fa < backup.sql
```

### Cloud Deployment Commands

```bash
# Start services
docker-compose -f docker-compose.cloud.yml up -d

# Scale backend
docker-compose -f docker-compose.cloud.yml up -d --scale backend=3

# View specific service logs
docker-compose -f docker-compose.cloud.yml logs -f backend
docker-compose -f docker-compose.cloud.yml logs -f frontend

# Update services
docker-compose -f docker-compose.cloud.yml pull
docker-compose -f docker-compose.cloud.yml up -d --force-recreate
```

---

## Monitoring and Maintenance

### Health Checks

All services include health checks:

```bash
# Check all service health
docker ps --format "table {{.Names}}\t{{.Status}}"

# Application health endpoint
curl http://localhost/health
```

### Log Management

```bash
# View application logs
docker-compose logs -f app

# View specific service logs
docker logs enterprise-2fa
docker logs enterprise-2fa-db
docker logs enterprise-2fa-redis
```

### Database Management

```bash
# Connect to database
docker exec -it enterprise-2fa-db psql -U twofa_user enterprise_2fa

# Create backup
docker exec enterprise-2fa-db pg_dump -U twofa_user enterprise_2fa > backup_$(date +%Y%m%d_%H%M%S).sql

# Monitor database size
docker exec enterprise-2fa-db psql -U twofa_user -d enterprise_2fa -c "SELECT pg_database_size('enterprise_2fa');"
```

### Redis Management

```bash
# Connect to Redis
docker exec -it enterprise-2fa-redis redis-cli -a your-redis-password

# Monitor Redis
docker exec enterprise-2fa-redis redis-cli -a your-redis-password info
```

---

## SSL/TLS Configuration

### Self-Hosting with SSL

1. **Generate certificates** (Let's Encrypt recommended):
   ```bash
   # Using certbot
   certbot certonly --standalone -d your-domain.com
   ```

2. **Update docker-compose configuration**:
   ```yaml
   services:
     app:
       ports:
         - "80:80"
         - "443:443"
       volumes:
         - /etc/letsencrypt:/etc/letsencrypt:ro
   ```

3. **Update environment**:
   ```bash
   TLS_ENABLED=true
   SSL_CERT_PATH=/etc/letsencrypt/live/your-domain.com/fullchain.pem
   SSL_KEY_PATH=/etc/letsencrypt/live/your-domain.com/privkey.pem
   ```

### Cloud Deployment SSL

SSL is automatically managed by Traefik using Let's Encrypt when you set:
```bash
DOMAIN=your-domain.com
ACME_EMAIL=admin@your-domain.com
```

---

## Troubleshooting

### Common Issues

1. **Container won't start**
   ```bash
   # Check logs
   docker-compose logs app
   
   # Verify environment variables
   docker-compose config
   ```

2. **Database connection issues**
   ```bash
   # Test database connectivity
   docker exec enterprise-2fa-db pg_isready -U twofa_user
   
   # Check database logs
   docker-compose logs postgres
   ```

3. **Frontend not loading**
   ```bash
   # Check nginx configuration
   docker exec enterprise-2fa cat /etc/nginx/conf.d/default.conf
   
   # Check frontend build
   docker exec enterprise-2fa ls -la /usr/share/nginx/html
   ```

4. **API not responding**
   ```bash
   # Check backend health
   curl http://localhost:8080/health
   
   # Check backend logs
   docker-compose logs backend
   ```

### Performance Tuning

1. **Database optimization**:
   ```bash
   # Add to postgres environment
   POSTGRES_SHARED_PRELOAD_LIBRARIES=pg_stat_statements
   POSTGRES_MAX_CONNECTIONS=200
   ```

2. **Redis optimization**:
   ```bash
   # Add to redis command
   --maxmemory 256mb --maxmemory-policy allkeys-lru
   ```

---

## Security Considerations

1. **Change default passwords** in `.env`
2. **Use strong JWT secrets** (minimum 32 characters)
3. **Enable TLS/SSL** for production
4. **Regular backups** of database
5. **Monitor logs** for suspicious activity
6. **Keep containers updated**

---

## Migration between Deployment Types

### From Separate Services to All-in-One

1. **Backup existing data**:
   ```bash
   docker exec enterprise-2fa-db pg_dump -U twofa_user enterprise_2fa > migration_backup.sql
   ```

2. **Stop old deployment**:
   ```bash
   docker-compose -f docker-compose.cloud.yml down
   ```

3. **Start new deployment**:
   ```bash
   docker-compose -f docker-compose.self-host.yml up -d
   ```

4. **Restore data**:
   ```bash
   docker exec -i enterprise-2fa-db psql -U twofa_user enterprise_2fa < migration_backup.sql
   ```

### From All-in-One to Separate Services

Follow the same process but reverse the compose files.

---

## Support

For issues and questions:
- Check the logs first: `docker-compose logs`
- Review this documentation
- Check the GitHub repository for known issues
- Create an issue with detailed logs and configuration (remove sensitive data)