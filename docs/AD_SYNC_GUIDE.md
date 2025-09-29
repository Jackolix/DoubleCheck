# Active Directory Sync Guide

This guide explains how to set up and use the Active Directory synchronization feature to automatically import users from your Entra ID (Azure AD) or on-premises Active Directory.

## Overview

The AD sync service allows you to:
- Automatically import users from LDAP (on-premises AD) or Microsoft Graph API (Entra ID)
- Schedule regular synchronization
- Map AD attributes to user fields
- Track sync history and monitor status
- Test connections before enabling sync

## Configuration

### 1. Basic Setup

The AD sync configuration is stored in the database and can be managed via the API endpoints or web interface.

**Configuration File Example:**
```json
{
  "enabled": true,
  "sync_mode": "ldap",
  "schedule": "0 */6 * * *",
  "default_org": "default.local"
}
```

### 2. LDAP Configuration (On-premises AD)

For on-premises Active Directory, configure LDAP connection:

```json
{
  "sync_mode": "ldap",
  "ldap_server": "dc.company.local",
  "ldap_port": 389,
  "ldap_base_dn": "DC=company,DC=local",
  "ldap_bind_user": "CN=Service Account,OU=Service Accounts,DC=company,DC=local",
  "ldap_bind_pass": "your_service_account_password",
  "ldap_filter": "(&(objectClass=user)(!(objectClass=computer))(!(userAccountControl:1.2.840.113556.1.4.803:=2)))",
  "ldap_tls_skip_verify": false
}
```

**LDAP Service Account Requirements:**
- Read access to the users you want to sync
- Minimum permissions: "Read" on user objects
- Recommended: Dedicated service account with limited privileges

**Common LDAP Filters:**
- All active users: `(&(objectClass=user)(!(objectClass=computer))(!(userAccountControl:1.2.840.113556.1.4.803:=2)))`
- Users in specific OU: `(&(objectClass=user)(memberOf=CN=2FA Users,OU=Groups,DC=company,DC=local))`
- Exclude system accounts: `(&(objectClass=user)(!(objectClass=computer))(!(sAMAccountName=krbtgt)))`

### 3. Entra ID Configuration (Azure AD)

For Entra ID (Azure AD), configure Microsoft Graph API access:

```json
{
  "sync_mode": "entra",
  "entra_tenant_id": "your-tenant-id-here",
  "entra_client_id": "your-app-client-id",
  "entra_client_secret": "your-app-client-secret",
  "entra_filter": "accountEnabled eq true"
}
```

**Azure App Registration Setup:**
1. Go to Azure Portal > App Registrations
2. Create new app registration
3. Add API permissions: `Microsoft Graph > Application > User.Read.All`
4. Grant admin consent
5. Create client secret
6. Use Application ID as `client_id`

**Common Entra Filters:**
- Active users only: `accountEnabled eq true`
- Specific department: `department eq 'IT'`
- Exclude guests: `userType eq 'Member'`

### 4. Attribute Mapping

Configure how AD attributes map to user fields:

```json
{
  "attribute_map": {
    "username": "sAMAccountName",
    "domain": "",
    "display_name": "displayName", 
    "email": "mail",
    "user_sid": "objectSid",
    "department": "department",
    "title": "title"
  }
}
```

**Common Attribute Mappings:**

| User Field | LDAP Attribute | Entra Attribute | Description |
|------------|----------------|-----------------|-------------|
| username | sAMAccountName | userPrincipalName | Login username |
| display_name | displayName | displayName | Full name |
| email | mail | mail | Email address |
| user_sid | objectSid | id | Unique identifier |
| department | department | department | Department |
| title | title | jobTitle | Job title |

## API Endpoints

### Configuration Management

**Get Current Configuration:**
```http
GET /api/v1/ad-sync/config
```

**Update Configuration:**
```http
PUT /api/v1/ad-sync/config
Content-Type: application/json

{
  "enabled": true,
  "sync_mode": "ldap",
  "schedule": "0 */6 * * *",
  "ldap_server": "dc.company.local",
  ...
}
```

**Test Connection:**
```http
POST /api/v1/ad-sync/test-connection
Content-Type: application/json

{
  "sync_mode": "ldap",
  "ldap_server": "dc.company.local",
  ...
}
```

### Sync Operations

**Start Manual Sync:**
```http
POST /api/v1/ad-sync/start
```

**Get Sync Status:**
```http
GET /api/v1/ad-sync/jobs/{jobId}
```

**Get Sync History:**
```http
GET /api/v1/ad-sync/history?limit=20
```

**Get Sync Statistics:**
```http
GET /api/v1/ad-sync/stats
```

## Scheduling

The sync service uses cron expressions for scheduling. Common patterns:

- Every 6 hours: `0 */6 * * *`
- Daily at 2 AM: `0 2 * * *`
- Every weekday at 6 AM: `0 6 * * 1-5`
- Every hour: `0 * * * *`

## Security Considerations

### LDAP Security
- Use service accounts with minimal required permissions
- Enable TLS/LDAPS when possible
- Store credentials securely
- Regularly rotate service account passwords
- Monitor service account usage

### Entra ID Security
- Use application permissions, not delegated
- Limit to `User.Read.All` permission only
- Rotate client secrets regularly
- Monitor application usage in Azure logs
- Consider using certificates instead of secrets

### General Security
- Enable audit logging for sync operations
- Review sync results regularly
- Test configuration changes in development first
- Implement monitoring and alerting
- Keep sync service updated

## Troubleshooting

### Common LDAP Issues

**Connection Failed:**
- Verify server address and port
- Check firewall rules
- Test with `ldapsearch` or similar tool
- Verify service account credentials

**No Users Found:**
- Check LDAP filter syntax
- Verify base DN is correct
- Confirm service account has read permissions
- Test filter with LDAP browser tool

**TLS/SSL Issues:**
- Check certificate validity
- Set `ldap_tls_skip_verify: true` for testing only
- Verify server supports TLS on specified port

### Common Entra ID Issues

**Authentication Failed:**
- Verify tenant ID, client ID, and secret
- Check application permissions
- Ensure admin consent granted
- Verify secret hasn't expired

**No Users Returned:**
- Check filter syntax (OData format)
- Verify application has User.Read.All permission
- Test with Graph Explorer
- Check rate limiting

### Sync Issues

**Users Not Created:**
- Check database permissions
- Verify organization exists
- Review error logs
- Confirm attribute mappings

**Partial Sync:**
- Check batch processing
- Review timeout settings
- Monitor memory usage
- Check database connection limits

## Monitoring and Logging

### Sync Job Tracking
- All sync jobs are tracked in `ad_sync_jobs` table
- Includes start time, duration, results, and errors
- Failed jobs include detailed error messages

### Log Locations
- Application logs: Check Go application output
- Scheduler logs: Cron execution logs
- Database logs: PostgreSQL logs for sync operations

### Key Metrics to Monitor
- Sync success rate
- Sync duration
- Users created/updated per sync
- Error frequency and types
- Connection failures

## Best Practices

1. **Start Small:** Begin with a small user group and limited schedule
2. **Test Thoroughly:** Use test connection before enabling
3. **Monitor Initially:** Watch first few sync runs closely  
4. **Gradual Rollout:** Increase scope after successful testing
5. **Regular Maintenance:** Review logs and performance regularly
6. **Backup Strategy:** Backup database before major configuration changes
7. **Documentation:** Document your specific configuration and customizations

## Advanced Configuration

### Custom Filters
Create complex LDAP filters for specific user groups:

```
(&(objectClass=user)
  (!(objectClass=computer))
  (!(userAccountControl:1.2.840.113556.1.4.803:=2))
  (memberOf=CN=2FA Users,OU=Security Groups,DC=company,DC=local))
```

### Multiple Domains
For multi-domain environments, run separate sync configurations or use forest-wide service accounts.

### Attribute Extensions
The system can be extended to sync additional attributes by modifying the User model and attribute mapping configuration.

## Support

For additional help:
1. Check application logs first
2. Test connection independently
3. Review configuration against this guide
4. Check database for sync job details
5. Consider security and permission issues