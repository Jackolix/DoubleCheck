import React from 'react';
import { Alert, Button } from 'antd';
import { LockOutlined, CrownOutlined } from '@ant-design/icons';
import { isFeatureEnabled, isCloudDeployment, getBrandingConfig } from '../config/features';

interface FeatureGateProps {
  feature: string;
  children: React.ReactNode;
  fallback?: React.ReactNode;
  showUpgradeMessage?: boolean;
}

const FeatureGate: React.FC<FeatureGateProps> = ({ 
  feature, 
  children, 
  fallback,
  showUpgradeMessage = true 
}) => {
  const featureEnabled = isFeatureEnabled(feature as any);
  const isCloud = isCloudDeployment();
  const branding = getBrandingConfig();

  if (featureEnabled) {
    return <>{children}</>;
  }

  if (fallback) {
    return <>{fallback}</>;
  }

  if (!showUpgradeMessage) {
    return null;
  }

  // Default upgrade message
  const getFeatureDisplayName = (featureName: string): string => {
    const featureNames: Record<string, string> = {
      multiTenant: 'Multi-Tenant Support',
      landingPage: 'Landing Page',
      organizationManagement: 'Organization Management',
      billing: 'Billing & Subscriptions',
      analytics: 'Advanced Analytics',
      ssoIntegration: 'SSO Integration',
    };
    return featureNames[featureName] || featureName;
  };

  return (
    <div style={{ padding: '20px', textAlign: 'center' }}>
      <Alert
        message={`${getFeatureDisplayName(feature)} Not Available`}
        description={
          <div style={{ marginTop: '12px' }}>
            <div style={{ marginBottom: '16px', fontSize: '14px' }}>
              {isCloud 
                ? `This feature requires a higher subscription tier.`
                : `This feature is available in the cloud version of Enterprise 2FA.`
              }
            </div>
            <div style={{ display: 'flex', gap: '12px', justifyContent: 'center' }}>
              {!isCloud && (
                <Button 
                  type="primary" 
                  icon={<CrownOutlined />}
                  onClick={() => window.open('https://your-cloud-service.com/signup', '_blank')}
                >
                  Try Cloud Version
                </Button>
              )}
              <Button 
                icon={<LockOutlined />}
                onClick={() => window.open('mailto:sales@yourcompany.com?subject=Enterprise 2FA Upgrade', '_blank')}
              >
                Contact Sales
              </Button>
            </div>
            {branding.showPoweredBy && (
              <div style={{ 
                marginTop: '16px', 
                fontSize: '12px', 
                color: '#8c8c8c',
                borderTop: '1px solid #f0f0f0',
                paddingTop: '12px'
              }}>
                🤖 Powered by <a href="https://github.com/your-repo" target="_blank" rel="noopener noreferrer">Enterprise 2FA</a>
              </div>
            )}
          </div>
        }
        type="info"
        showIcon
      />
    </div>
  );
};

// HOC for protecting routes
export const withFeatureGate = (feature: string, fallback?: React.ReactNode) => {
  return <P extends object>(Component: React.ComponentType<P>) => {
    const WrappedComponent: React.FC<P> = (props) => {
      return (
        <FeatureGate feature={feature} fallback={fallback}>
          <Component {...props} />
        </FeatureGate>
      );
    };

    WrappedComponent.displayName = `withFeatureGate(${Component.displayName || Component.name})`;
    return WrappedComponent;
  };
};

// Hook for checking features in components
export const useFeature = (feature: string) => {
  return {
    enabled: isFeatureEnabled(feature as any),
    isCloud: isCloudDeployment(),
  };
};

// Component for conditional rendering based on features
export const FeatureFlag: React.FC<{
  feature: string;
  children: React.ReactNode;
  fallback?: React.ReactNode;
}> = ({ feature, children, fallback = null }) => {
  const featureEnabled = isFeatureEnabled(feature as any);
  
  return featureEnabled ? <>{children}</> : <>{fallback}</>;
};

export default FeatureGate;