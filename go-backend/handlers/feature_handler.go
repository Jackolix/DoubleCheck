package handlers

import (
	"net/http"
	"github.com/gin-gonic/gin"
	"your-project/services"
	"your-project/middleware"
)

type FeatureHandler struct {
	licenseService *services.LicenseService
}

func NewFeatureHandler(licenseService *services.LicenseService) *FeatureHandler {
	return &FeatureHandler{
		licenseService: licenseService,
	}
}

// GetFeatureConfiguration returns the current feature configuration
func (fh *FeatureHandler) GetFeatureConfiguration(c *gin.Context) {
	licenseInfo := fh.licenseService.GetLicenseInfo()
	
	// Create feature configuration response
	response := map[string]interface{}{
		"deployment": map[string]interface{}{
			"mode": getDeploymentMode(licenseInfo.Type),
			"description": licenseInfo.Type + " deployment with appropriate features",
		},
		"features": map[string]interface{}{
			"multiTenant": map[string]interface{}{
				"enabled": fh.licenseService.IsFeatureEnabled("multi_tenant"),
				"description": "Multi-tenant organization support",
			},
			"landingPage": map[string]interface{}{
				"enabled": fh.licenseService.IsFeatureEnabled("landing_page"),
				"description": "Marketing landing page with sign-up",
			},
			"organizationManagement": map[string]interface{}{
				"enabled": fh.licenseService.IsFeatureEnabled("organization_management"),
				"description": "Organization creation and management UI",
			},
			"billing": map[string]interface{}{
				"enabled": fh.licenseService.IsFeatureEnabled("billing"),
				"description": "Billing and subscription management",
			},
			"analytics": map[string]interface{}{
				"enabled": fh.licenseService.IsFeatureEnabled("analytics"),
				"description": "Advanced analytics and insights",
			},
			"ssoIntegration": map[string]interface{}{
				"enabled": fh.licenseService.IsFeatureEnabled("sso_integration"),
				"description": "Enterprise SSO integration",
			},
			"auditLogs": map[string]interface{}{
				"enabled": true, // Always enabled for security
				"description": "Comprehensive audit logging",
			},
			"apiRateLimiting": map[string]interface{}{
				"enabled": true, // Always enabled
				"description": "API rate limiting protection",
			},
		},
		"limits": map[string]interface{}{
			"maxUsers": getLimit(licenseInfo.MaxUsers),
			"maxMachines": getLimit(licenseInfo.MaxMachines),
			"maxOrganizations": getOrgLimit(licenseInfo.Type),
			"description": "Resource limits based on license type",
		},
		"branding": map[string]interface{}{
			"showPoweredBy": !fh.licenseService.IsCommercialLicense(),
			"customLogo": fh.licenseService.IsFeatureEnabled("custom_branding"),
			"customColors": fh.licenseService.IsFeatureEnabled("custom_branding"),
			"description": "Branding customization availability",
		},
		"license": map[string]interface{}{
			"type": licenseInfo.Type,
			"organization": licenseInfo.Organization,
			"expiresAt": licenseInfo.ExpiresAt,
			"isValid": licenseInfo.IsValid,
		},
	}
	
	c.JSON(http.StatusOK, response)
}

// GetLicenseStatus returns detailed license status
func (fh *FeatureHandler) GetLicenseStatus(c *gin.Context) {
	// This endpoint requires commercial license to access detailed info
	if !fh.licenseService.IsCommercialLicense() {
		c.JSON(http.StatusOK, gin.H{
			"type": "community",
			"features": []string{"basic_auth", "audit_logs"},
			"message": "Community license - upgrade for more features",
		})
		return
	}

	licenseInfo := fh.licenseService.GetLicenseInfo()
	maxUsers, maxMachines := fh.licenseService.GetResourceLimits()
	
	c.JSON(http.StatusOK, gin.H{
		"type": licenseInfo.Type,
		"organization": licenseInfo.Organization,
		"contactEmail": licenseInfo.ContactEmail,
		"features": licenseInfo.Features,
		"limits": gin.H{
			"maxUsers": maxUsers,
			"maxMachines": maxMachines,
		},
		"expiresAt": licenseInfo.ExpiresAt,
		"isValid": licenseInfo.IsValid,
		"lastValidation": licenseInfo.ValidationTime,
	})
}

// Multi-tenant organization endpoints (require commercial license)
func (fh *FeatureHandler) CreateOrganization(c *gin.Context) {
	if !fh.licenseService.IsFeatureEnabled("multi_tenant") {
		c.JSON(http.StatusForbidden, gin.H{
			"error": "Multi-tenant features not available",
			"message": "Upgrade to commercial license for multi-tenant support",
		})
		return
	}
	
	// Implementation for creating organizations
	c.JSON(http.StatusNotImplemented, gin.H{
		"message": "Organization creation not yet implemented",
	})
}

func (fh *FeatureHandler) ListOrganizations(c *gin.Context) {
	if !fh.licenseService.IsFeatureEnabled("multi_tenant") {
		c.JSON(http.StatusForbidden, gin.H{
			"error": "Multi-tenant features not available",
		})
		return
	}
	
	// Implementation for listing organizations
	c.JSON(http.StatusNotImplemented, gin.H{
		"message": "Organization listing not yet implemented",
	})
}

// Billing endpoints (require commercial license)
func (fh *FeatureHandler) GetBillingInfo(c *gin.Context) {
	if !fh.licenseService.IsFeatureEnabled("billing") {
		c.JSON(http.StatusForbidden, gin.H{
			"error": "Billing features not available",
			"message": "Contact support for billing information",
		})
		return
	}
	
	// Implementation for billing info
	c.JSON(http.StatusNotImplemented, gin.H{
		"message": "Billing integration not yet implemented",
	})
}

// Analytics endpoints (require commercial license)
func (fh *FeatureHandler) GetAnalytics(c *gin.Context) {
	if !fh.licenseService.IsFeatureEnabled("analytics") {
		c.JSON(http.StatusForbidden, gin.H{
			"error": "Advanced analytics not available",
			"message": "Basic reporting available in community version",
		})
		return
	}
	
	// Implementation for advanced analytics
	c.JSON(http.StatusNotImplemented, gin.H{
		"message": "Advanced analytics not yet implemented",
	})
}

// Helper functions
func getDeploymentMode(licenseType string) string {
	if licenseType == "community" {
		return "self-hosted"
	}
	return "cloud"
}

func getLimit(limit int) interface{} {
	if limit == 0 {
		return nil // unlimited
	}
	return limit
}

func getOrgLimit(licenseType string) interface{} {
	if licenseType == "community" {
		return 1
	}
	return "unlimited"
}

// Register feature routes
func (fh *FeatureHandler) RegisterRoutes(router *gin.RouterGroup, featureMiddleware *middleware.FeatureMiddleware) {
	// Public feature configuration endpoint
	router.GET("/config/features", fh.GetFeatureConfiguration)
	
	// License status (requires authentication but not commercial license)
	router.GET("/license/status", fh.GetLicenseStatus)
	
	// Commercial license required endpoints
	commercial := router.Group("/")
	commercial.Use(featureMiddleware.RequireCommercialLicense())
	{
		// Organization management
		orgs := commercial.Group("/organizations")
		orgs.Use(featureMiddleware.RequireFeature("multi_tenant"))
		{
			orgs.POST("/", fh.CreateOrganization)
			orgs.GET("/", fh.ListOrganizations)
		}
		
		// Billing
		billing := commercial.Group("/billing")
		billing.Use(featureMiddleware.RequireFeature("billing"))
		{
			billing.GET("/", fh.GetBillingInfo)
		}
		
		// Analytics
		analytics := commercial.Group("/analytics")
		analytics.Use(featureMiddleware.RequireFeature("analytics"))
		{
			analytics.GET("/", fh.GetAnalytics)
		}
	}
}