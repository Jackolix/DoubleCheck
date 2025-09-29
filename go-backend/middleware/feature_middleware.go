package middleware

import (
	"net/http"
	"github.com/gin-gonic/gin"
	"your-project/services"
)

type FeatureMiddleware struct {
	licenseService *services.LicenseService
}

func NewFeatureMiddleware(licenseService *services.LicenseService) *FeatureMiddleware {
	return &FeatureMiddleware{
		licenseService: licenseService,
	}
}

// RequireFeature middleware ensures a specific feature is enabled
func (fm *FeatureMiddleware) RequireFeature(featureName string) gin.HandlerFunc {
	return func(c *gin.Context) {
		if !fm.licenseService.IsFeatureEnabled(featureName) {
			c.JSON(http.StatusForbidden, gin.H{
				"error": "Feature not available",
				"feature": featureName,
				"message": "This feature is not enabled in your current license",
			})
			c.Abort()
			return
		}
		c.Next()
	}
}

// RequireCommercialLicense middleware ensures a commercial license is active
func (fm *FeatureMiddleware) RequireCommercialLicense() gin.HandlerFunc {
	return func(c *gin.Context) {
		if !fm.licenseService.IsCommercialLicense() {
			c.JSON(http.StatusForbidden, gin.H{
				"error": "Commercial license required",
				"message": "This feature requires a commercial license",
			})
			c.Abort()
			return
		}
		c.Next()
	}
}

// RequireCloudFeatures middleware ensures cloud features are available
func (fm *FeatureMiddleware) RequireCloudFeatures() gin.HandlerFunc {
	return func(c *gin.Context) {
		if !fm.licenseService.CanUseCloudFeatures() {
			c.JSON(http.StatusForbidden, gin.H{
				"error": "Cloud features not available",
				"message": "Cloud features require a valid commercial license",
			})
			c.Abort()
			return
		}
		c.Next()
	}
}

// InjectLicenseInfo middleware adds license information to the request context
func (fm *FeatureMiddleware) InjectLicenseInfo() gin.HandlerFunc {
	return func(c *gin.Context) {
		licenseInfo := fm.licenseService.GetLicenseInfo()
		c.Set("license", licenseInfo)
		c.Set("licenseType", licenseInfo.Type)
		c.Set("isCommercial", fm.licenseService.IsCommercialLicense())
		c.Next()
	}
}

// Feature flag helpers for use in handlers
func GetLicenseFromContext(c *gin.Context) *services.LicenseInfo {
	if license, exists := c.Get("license"); exists {
		return license.(*services.LicenseInfo)
	}
	return nil
}

func IsCommercialFromContext(c *gin.Context) bool {
	if isCommercial, exists := c.Get("isCommercial"); exists {
		return isCommercial.(bool)
	}
	return false
}

// Feature availability endpoint middleware
func (fm *FeatureMiddleware) FeatureEndpoint() gin.HandlerFunc {
	return func(c *gin.Context) {
		licenseInfo := fm.licenseService.GetLicenseInfo()
		
		// Create a map of available features
		availableFeatures := make(map[string]bool)
		for _, feature := range licenseInfo.Features {
			availableFeatures[feature] = true
		}
		
		// Add deployment mode information
		deploymentMode := "self-hosted"
		if fm.licenseService.IsCommercialLicense() {
			deploymentMode = "cloud"
		}
		
		response := gin.H{
			"deployment": gin.H{
				"mode": deploymentMode,
				"description": licenseInfo.Type + " deployment",
			},
			"features": gin.H{
				"multiTenant": gin.H{
					"enabled": availableFeatures["multi_tenant"],
					"description": "Multi-tenant organization support",
				},
				"landingPage": gin.H{
					"enabled": availableFeatures["landing_page"],
					"description": "Marketing landing page",
				},
				"organizationManagement": gin.H{
					"enabled": availableFeatures["organization_management"],
					"description": "Organization creation and management",
				},
				"billing": gin.H{
					"enabled": availableFeatures["billing"],
					"description": "Billing and subscription management",
				},
				"analytics": gin.H{
					"enabled": availableFeatures["analytics"],
					"description": "Advanced analytics and reporting",
				},
				"ssoIntegration": gin.H{
					"enabled": availableFeatures["sso_integration"],
					"description": "SSO provider integration",
				},
				"auditLogs": gin.H{
					"enabled": true, // Always enabled for security
					"description": "Audit logging",
				},
				"apiRateLimiting": gin.H{
					"enabled": true, // Always enabled
					"description": "API rate limiting",
				},
			},
			"limits": gin.H{
				"maxUsers": licenseInfo.MaxUsers,
				"maxMachines": licenseInfo.MaxMachines,
				"maxOrganizations": getMaxOrganizations(licenseInfo),
				"description": "Resource limits for current license",
			},
			"branding": gin.H{
				"showPoweredBy": !fm.licenseService.IsCommercialLicense(),
				"customLogo": availableFeatures["custom_branding"],
				"customColors": availableFeatures["custom_branding"],
				"description": "Branding customization options",
			},
		}
		
		c.JSON(http.StatusOK, response)
	}
}

func getMaxOrganizations(licenseInfo *services.LicenseInfo) interface{} {
	if licenseInfo.Type == "community" {
		return 1
	}
	return "unlimited"
}