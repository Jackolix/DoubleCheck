interface FeatureConfig {
  deployment: {
    mode: 'self-hosted' | 'cloud';
    description: string;
  };
  features: {
    multiTenant: { enabled: boolean; description: string };
    landingPage: { enabled: boolean; description: string };
    organizationManagement: { enabled: boolean; description: string };
    billing: { enabled: boolean; description: string };
    analytics: { enabled: boolean; description: string };
    ssoIntegration: { enabled: boolean; description: string };
    auditLogs: { enabled: boolean; description: string };
    apiRateLimiting: { enabled: boolean; description: string };
  };
  limits: {
    maxUsers: number | string | null;
    maxMachines: number | string | null;
    maxOrganizations: number | string;
    description: string;
  };
  branding: {
    showPoweredBy: boolean;
    customLogo: boolean;
    customColors: boolean;
    description: string;
  };
}

// Default self-hosted configuration
const defaultConfig: FeatureConfig = {
  deployment: {
    mode: 'self-hosted',
    description: 'Self-hosted deployment with core features'
  },
  features: {
    multiTenant: { enabled: false, description: 'Multi-tenant support disabled' },
    landingPage: { enabled: false, description: 'Direct login redirect' },
    organizationManagement: { enabled: false, description: 'Single organization mode' },
    billing: { enabled: false, description: 'No billing features' },
    analytics: { enabled: false, description: 'Basic reporting only' },
    ssoIntegration: { enabled: false, description: 'Local authentication only' },
    auditLogs: { enabled: true, description: 'Basic audit logging' },
    apiRateLimiting: { enabled: true, description: 'Basic rate limiting' }
  },
  limits: {
    maxUsers: null,
    maxMachines: null,
    maxOrganizations: 1,
    description: 'No limits for self-hosted'
  },
  branding: {
    showPoweredBy: true,
    customLogo: false,
    customColors: false,
    description: 'Default branding'
  }
};

// Feature configuration - loaded from environment or API
let featureConfig: FeatureConfig = defaultConfig;

// Initialize features from environment variables or API
export const initializeFeatures = async (): Promise<void> => {
  try {
    // Try to load from environment variable (build-time)
    const buildTimeConfig = import.meta.env.VITE_FEATURE_CONFIG;
    if (buildTimeConfig) {
      featureConfig = JSON.parse(buildTimeConfig);
      return;
    }

    // Try to load from API (runtime)
    const response = await fetch('/api/v1/config/features');
    if (response.ok) {
      featureConfig = await response.json();
      return;
    }

    // Fall back to checking specific environment variables or force enable for development
    featureConfig = {
      ...defaultConfig,
      deployment: {
        mode: (import.meta.env.VITE_DEPLOYMENT_MODE as 'self-hosted' | 'cloud') || 'self-hosted',
        description: 'Environment configured'
      },
      features: {
        ...defaultConfig.features,
        landingPage: {
          enabled: import.meta.env.VITE_SHOW_LANDING_PAGE === 'true',
          description: 'Environment configured'
        },
        multiTenant: {
          enabled: import.meta.env.VITE_MULTI_TENANT === 'true',
          description: 'Environment configured'
        }
      }
    };
  } catch (error) {
    console.warn('Failed to load feature configuration, using defaults:', error);
    featureConfig = {
      ...defaultConfig,
      features: {
        ...defaultConfig.features,
        landingPage: {
          enabled: import.meta.env.VITE_SHOW_LANDING_PAGE === 'true',
          description: 'Fallback enabled'
        }
      }
    };
  }
};

// Feature flag helpers
export const isFeatureEnabled = (featureName: keyof FeatureConfig['features']): boolean => {
  return featureConfig.features[featureName]?.enabled ?? false;
};

export const getDeploymentMode = (): 'self-hosted' | 'cloud' => {
  return featureConfig.deployment.mode;
};

export const isCloudDeployment = (): boolean => {
  return getDeploymentMode() === 'cloud';
};

export const isSelfHosted = (): boolean => {
  return getDeploymentMode() === 'self-hosted';
};

export const shouldShowLandingPage = (): boolean => {
  return isFeatureEnabled('landingPage');
};

export const isMultiTenant = (): boolean => {
  return isFeatureEnabled('multiTenant');
};

export const hasOrganizationManagement = (): boolean => {
  return isFeatureEnabled('organizationManagement');
};

export const hasBilling = (): boolean => {
  return isFeatureEnabled('billing');
};

export const hasAdvancedAnalytics = (): boolean => {
  return isFeatureEnabled('analytics');
};

export const hasSSOIntegration = (): boolean => {
  return isFeatureEnabled('ssoIntegration');
};

export const getResourceLimits = () => {
  return featureConfig.limits;
};

export const getBrandingConfig = () => {
  return featureConfig.branding;
};

export const getFullConfig = (): FeatureConfig => {
  return featureConfig;
};

// Export for debugging
export const debugFeatures = () => {
  console.log('Current feature configuration:', featureConfig);
};