import React, { useState, useEffect } from 'react';
import {
  Steps,
  Card,
  Form,
  Input,
  Radio,
  Switch,
  Button,
  Space,
  Alert,
  Typography,
  Row,
  Col,
  InputNumber,
  Select,
  Divider,
  Tooltip,
  message
} from 'antd';
import {
  SafetyOutlined,
  SettingOutlined,
  CheckCircleOutlined,
  InfoCircleOutlined,
  ExclamationCircleOutlined
} from '@ant-design/icons';
import type { ADSyncConfig, ConnectionTestResult } from '../../types/api';
import { testADConnection, updateADSyncConfig } from '../../services/api';
import { EntraGroupSelector } from './EntraGroupSelector';

const { Title, Text, Paragraph } = Typography;
const { Option } = Select;

interface ADSyncWizardProps {
  initialConfig?: ADSyncConfig;
  onComplete?: (config: ADSyncConfig) => void;
  onCancel?: () => void;
}

export const ADSyncWizard: React.FC<ADSyncWizardProps> = ({
  initialConfig,
  onComplete,
  onCancel
}) => {
  // Try to restore state from sessionStorage first
  const getStoredState = () => {
    try {
      const stored = sessionStorage.getItem('ad-sync-wizard-state');
      if (stored) {
        const parsedState = JSON.parse(stored);
        return {
          currentStep: parsedState.currentStep || 0,
          config: parsedState.config || initialConfig || {
            enabled: false,
            sync_mode: 'ldap',
          }
        };
      }
    } catch (error) {
      console.warn('Failed to restore AD sync wizard state:', error);
    }
    return {
      currentStep: 0,
      config: initialConfig || {
        enabled: false,
        sync_mode: 'ldap',
      }
    };
  };

  const storedState = getStoredState();
  const [currentStep, setCurrentStep] = useState(storedState.currentStep);
  const [form] = Form.useForm();
  const [config, setConfig] = useState<Partial<ADSyncConfig>>({
    ...storedState.config,
    ldap_port: storedState.config.ldap_port || 389,
    ldap_tls_skip_verify: storedState.config.ldap_tls_skip_verify || false,
    schedule: storedState.config.schedule || '0 */6 * * *',
    attribute_map: storedState.config.attribute_map || {
      username: 'sAMAccountName',
      display_name: 'displayName',
      email: 'mail',
      user_sid: 'objectSid',
      department: 'department',
      title: 'title'
    }
  });
  const [testResult, setTestResult] = useState<ConnectionTestResult | null>(null);
  const [isTestingConnection, setIsTestingConnection] = useState(false);
  const [isSaving, setIsSaving] = useState(false);

  // Save state to sessionStorage whenever it changes
  useEffect(() => {
    try {
      const stateToSave = {
        currentStep,
        config
      };
      sessionStorage.setItem('ad-sync-wizard-state', JSON.stringify(stateToSave));
    } catch (error) {
      console.warn('Failed to save AD sync wizard state:', error);
    }
  }, [currentStep, config]);

  // Clear stored state when wizard is completed or cancelled
  const clearStoredState = () => {
    try {
      sessionStorage.removeItem('ad-sync-wizard-state');
    } catch (error) {
      console.warn('Failed to clear AD sync wizard state:', error);
    }
  };

  useEffect(() => {
    form.setFieldsValue(config);
  }, [config, form]);

  const steps = [
    {
      title: 'Connection Type',
      icon: <SafetyOutlined />,
      description: 'Choose your Active Directory connection method'
    },
    {
      title: 'Connection Settings',
      icon: <SettingOutlined />,
      description: 'Configure connection parameters'
    },
    {
      title: 'Attribute Mapping',
      icon: <InfoCircleOutlined />,
      description: 'Map AD attributes to user fields'
    },
    {
      title: 'Test & Activate',
      icon: <CheckCircleOutlined />,
      description: 'Test connection and activate sync'
    }
  ];

  const handleNext = async () => {
    try {
      const values = await form.validateFields();
      setConfig((prev: Partial<ADSyncConfig>) => ({ ...prev, ...values }));
      setCurrentStep((prev: number) => prev + 1);
    } catch (error) {
      console.error('Validation failed:', error);
    }
  };

  const handlePrev = () => {
    setCurrentStep((prev: number) => prev - 1);
  };

  const testConnection = async () => {
    try {
      const values = await form.validateFields();
      const testConfig = { ...config, ...values };
      
      setIsTestingConnection(true);
      setTestResult(null);
      
      const result = await testADConnection(testConfig as ADSyncConfig);
      setTestResult(result);
      
      if (result.success && result.connected) {
        message.success('Connection test successful!');
      } else {
        message.error(result.message || 'Connection test failed');
      }
    } catch (error) {
      message.error('Failed to test connection');
      console.error('Connection test error:', error);
    } finally {
      setIsTestingConnection(false);
    }
  };

  const handleFinish = async () => {
    try {
      const values = await form.validateFields();
      const finalConfig = { ...config, ...values } as ADSyncConfig;
      
      console.log('Form values:', values);
      console.log('Config state:', config);
      console.log('Final config being sent:', finalConfig);
      
      setIsSaving(true);
      await updateADSyncConfig(finalConfig);
      
      message.success('AD sync configuration saved successfully!');
      clearStoredState();
      onComplete?.(finalConfig);
    } catch (error) {
      message.error('Failed to save configuration');
      console.error('Save error:', error);
    } finally {
      setIsSaving(false);
    }
  };

  const renderConnectionTypeStep = () => (
    <Card>
      <Title level={4}>Choose Connection Method</Title>
      <Paragraph>
        Select how you want to connect to your Active Directory:
      </Paragraph>
      
      <Form.Item name="sync_mode" rules={[{ required: true }]}>
        <Radio.Group onChange={(e) => setConfig(prev => ({ ...prev, sync_mode: e.target.value }))}>
          <Space direction="vertical" size="large" style={{ width: '100%' }}>
            <Card size="small" style={{ cursor: 'pointer' }}>
              <Radio value="ldap">
                <Space>
                  <SafetyOutlined style={{ fontSize: 16, color: '#1890ff' }} />
                  <div>
                    <Text strong>On-Premises Active Directory (LDAP)</Text>
                    <div><Text type="secondary">Connect directly to your domain controllers via LDAP/LDAPS</Text></div>
                  </div>
                </Space>
              </Radio>
            </Card>
            
            <Card size="small" style={{ cursor: 'pointer' }}>
              <Radio value="entra">
                <Space>
                  <SafetyOutlined style={{ fontSize: 16, color: '#52c41a' }} />
                  <div>
                    <Text strong>Entra ID / Azure Active Directory</Text>
                    <div><Text type="secondary">Connect to Azure AD using Microsoft Graph API</Text></div>
                  </div>
                </Space>
              </Radio>
            </Card>
          </Space>
        </Radio.Group>
      </Form.Item>

      <Alert
        type="info"
        message="Connection Requirements"
        description="Ensure you have the necessary permissions and network access for your chosen method."
        showIcon
        style={{ marginTop: 16 }}
      />
    </Card>
  );

  const renderLDAPSettings = () => (
    <Card>
      <Title level={4}>LDAP Connection Settings</Title>
      
      <Row gutter={16}>
        <Col span={12}>
          <Form.Item
            name="ldap_server"
            label="LDAP Server"
            rules={[{ required: true, message: 'Please enter LDAP server address' }]}
          >
            <Input placeholder="dc.company.local" />
          </Form.Item>
        </Col>
        <Col span={12}>
          <Form.Item
            name="ldap_port"
            label="Port"
            rules={[{ required: true, message: 'Please enter LDAP port' }]}
          >
            <InputNumber min={1} max={65535} placeholder="389" style={{ width: '100%' }} />
          </Form.Item>
        </Col>
      </Row>

      <Form.Item
        name="ldap_base_dn"
        label="Base DN"
        rules={[{ required: true, message: 'Please enter base DN' }]}
      >
        <Input placeholder="DC=company,DC=local" />
      </Form.Item>

      <Row gutter={16}>
        <Col span={12}>
          <Form.Item
            name="ldap_bind_user"
            label="Bind User"
            rules={[{ required: true, message: 'Please enter bind user' }]}
          >
            <Input placeholder="CN=Service Account,OU=Service Accounts,DC=company,DC=local" />
          </Form.Item>
        </Col>
        <Col span={12}>
          <Form.Item
            name="ldap_bind_pass"
            label="Password"
            rules={[{ required: true, message: 'Please enter password' }]}
          >
            <Input.Password placeholder="Service account password" />
          </Form.Item>
        </Col>
      </Row>

      <Form.Item
        name="ldap_filter"
        label={
          <Space>
            LDAP Filter
            <Tooltip title="LDAP filter to select users. Default filters out disabled accounts and computer objects.">
              <InfoCircleOutlined />
            </Tooltip>
          </Space>
        }
      >
        <Input.TextArea
          rows={3}
          placeholder="(&(objectClass=user)(!(objectClass=computer))(!(userAccountControl:1.2.840.113556.1.4.803:=2)))"
        />
      </Form.Item>

      <Form.Item name="ldap_tls_skip_verify" valuePropName="checked">
        <Switch />
        <Text style={{ marginLeft: 8 }}>Skip TLS certificate verification (not recommended for production)</Text>
      </Form.Item>

      <Alert
        type="warning"
        message="Security Notice"
        description="Use a dedicated service account with minimal required permissions. Enable TLS in production environments."
        showIcon
      />
    </Card>
  );

  const renderEntraSettings = () => (
    <Card>
      <Title level={4}>Entra ID (Azure AD) Settings</Title>
      
      <Alert
        type="info"
        message="Before you start"
        description={
          <div>
            <p>You need to register an application in Azure Portal:</p>
            <ol>
              <li>Go to Azure Portal → App Registrations</li>
              <li>Create new registration</li>
              <li>Add API permission: Microsoft Graph → Application → User.Read.All</li>
              <li>Grant admin consent</li>
              <li>Create client secret</li>
            </ol>
          </div>
        }
        showIcon
        style={{ marginBottom: 16 }}
      />

      <Row gutter={16}>
        <Col span={8}>
          <Form.Item
            name="entra_tenant_id"
            label="Tenant ID"
            rules={[{ required: true, message: 'Please enter tenant ID' }]}
          >
            <Input placeholder="xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx" />
          </Form.Item>
        </Col>
        <Col span={8}>
          <Form.Item
            name="entra_client_id"
            label="Client ID"
            rules={[{ required: true, message: 'Please enter client ID' }]}
          >
            <Input placeholder="xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx" />
          </Form.Item>
        </Col>
        <Col span={8}>
          <Form.Item
            name="entra_client_secret"
            label="Client Secret"
            rules={[{ required: true, message: 'Please enter client secret' }]}
          >
            <Input.Password placeholder="Client secret from Azure" />
          </Form.Item>
        </Col>
      </Row>

      <Form.Item
        name="entra_filter"
        label={
          <Space>
            OData Filter
            <Tooltip title="Optional OData filter to limit users. Example: accountEnabled eq true">
              <InfoCircleOutlined />
            </Tooltip>
          </Space>
        }
      >
        <Input placeholder="accountEnabled eq true" />
      </Form.Item>

      <EntraGroupSelector
        config={config as ADSyncConfig}
        selectedGroupId={config.entra_group_id}
        selectedGroupName={config.entra_group_name}
        onGroupSelect={(groupId, groupName) => {
          const newConfig = { ...config, entra_group_id: groupId, entra_group_name: groupName };
          setConfig(newConfig);
          form.setFieldsValue({ entra_group_id: groupId, entra_group_name: groupName });
        }}
      />
    </Card>
  );

  const renderConnectionSettings = () => (
    <>
      {config.sync_mode === 'ldap' ? renderLDAPSettings() : renderEntraSettings()}
      
      <Card style={{ marginTop: 16 }}>
        <Title level={4}>General Settings</Title>
        
        <Row gutter={16}>
          <Col span={12}>
            <Form.Item
              name="schedule"
              label={
                <Space>
                  Sync Schedule
                  <Tooltip title="Cron expression for automatic sync. Leave empty to disable scheduled sync.">
                    <InfoCircleOutlined />
                  </Tooltip>
                </Space>
              }
            >
              <Select placeholder="Select schedule or enter custom cron">
                <Option value="0 */6 * * *">Every 6 hours</Option>
                <Option value="0 2 * * *">Daily at 2 AM</Option>
                <Option value="0 6 * * 1-5">Weekdays at 6 AM</Option>
                <Option value="0 * * * *">Every hour</Option>
                <Option value="">Manual sync only</Option>
              </Select>
            </Form.Item>
          </Col>
          <Col span={12}>
            <Form.Item
              name="default_org"
              label="Default Organization"
            >
              <Input placeholder="default.local" />
            </Form.Item>
          </Col>
        </Row>
      </Card>
    </>
  );

  const renderAttributeMapping = () => (
    <Card>
      <Title level={4}>Attribute Mapping</Title>
      <Paragraph>
        Map Active Directory attributes to user fields in the system.
      </Paragraph>

      <Row gutter={16}>
        <Col span={12}>
          <Form.Item
            name={['attribute_map', 'username']}
            label="Username Attribute"
            rules={[{ required: true }]}
          >
            <Select>
              <Option value="sAMAccountName">sAMAccountName</Option>
              <Option value="userPrincipalName">userPrincipalName</Option>
              <Option value="cn">cn</Option>
            </Select>
          </Form.Item>
        </Col>
        <Col span={12}>
          <Form.Item
            name={['attribute_map', 'display_name']}
            label="Display Name"
            rules={[{ required: true }]}
          >
            <Select>
              <Option value="displayName">displayName</Option>
              <Option value="cn">cn</Option>
              <Option value="name">name</Option>
            </Select>
          </Form.Item>
        </Col>
      </Row>

      <Row gutter={16}>
        <Col span={12}>
          <Form.Item
            name={['attribute_map', 'email']}
            label="Email Attribute"
            rules={[{ required: true }]}
          >
            <Select>
              <Option value="mail">mail</Option>
              <Option value="userPrincipalName">userPrincipalName</Option>
              <Option value="proxyAddresses">proxyAddresses</Option>
            </Select>
          </Form.Item>
        </Col>
        <Col span={12}>
          <Form.Item
            name={['attribute_map', 'user_sid']}
            label="User ID Attribute"
            rules={[{ required: true }]}
          >
            <Select>
              <Option value="objectSid">objectSid (LDAP)</Option>
              <Option value="objectGUID">objectGUID (LDAP)</Option>
              <Option value="id">id (Entra ID)</Option>
            </Select>
          </Form.Item>
        </Col>
      </Row>

      <Row gutter={16}>
        <Col span={12}>
          <Form.Item
            name={['attribute_map', 'department']}
            label="Department (Optional)"
          >
            <Select allowClear>
              <Option value="department">department</Option>
              <Option value="company">company</Option>
              <Option value="ou">ou</Option>
            </Select>
          </Form.Item>
        </Col>
        <Col span={12}>
          <Form.Item
            name={['attribute_map', 'title']}
            label="Job Title (Optional)"
          >
            <Select allowClear>
              <Option value="title">title</Option>
              <Option value="jobTitle">jobTitle</Option>
              <Option value="description">description</Option>
            </Select>
          </Form.Item>
        </Col>
      </Row>

      <Alert
        type="info"
        message="Attribute Mapping Tips"
        description="Choose attributes that are consistently populated in your AD. Optional fields can be left empty."
        showIcon
      />
    </Card>
  );

  const renderTestStep = () => (
    <Card>
      <Title level={4}>Test Connection & Activate</Title>
      
      <Space direction="vertical" size="large" style={{ width: '100%' }}>
        <div>
          <Paragraph>
            Test your connection settings before activating the sync service.
          </Paragraph>
          
          <Button
            type="primary"
            icon={<CheckCircleOutlined />}
            onClick={testConnection}
            loading={isTestingConnection}
            size="large"
          >
            Test Connection
          </Button>
        </div>

        {testResult && (
          <Alert
            type={testResult.success && testResult.connected ? 'success' : 'error'}
            message={testResult.success && testResult.connected ? 'Connection Successful' : 'Connection Failed'}
            description={testResult.message}
            showIcon
            icon={testResult.success && testResult.connected ? <CheckCircleOutlined /> : <ExclamationCircleOutlined />}
          />
        )}

        <Divider />

        <div>
          <Title level={5}>Activation Settings</Title>
          
          <Form.Item name="enabled" valuePropName="checked">
            <Switch onChange={(checked) => {
              console.log('Switch changed to:', checked);
              form.setFieldValue('enabled', checked);
              setConfig((prev: Partial<ADSyncConfig>) => ({ ...prev, enabled: checked }));
            }} />
            <Text strong style={{ marginLeft: 12 }}>Enable AD Sync</Text>
          </Form.Item>
          
          <Paragraph type="secondary">
            When enabled, users will be automatically synced from your Active Directory based on the configured schedule.
            You can also trigger manual syncs at any time.
          </Paragraph>
        </div>

        {testResult?.success && testResult.connected && (
          <Alert
            type="success"
            message="Ready to Save"
            description="Connection test passed! You can now save and activate the AD sync configuration."
            showIcon
          />
        )}
      </Space>
    </Card>
  );

  const renderStepContent = () => {
    switch (currentStep) {
      case 0:
        return renderConnectionTypeStep();
      case 1:
        return renderConnectionSettings();
      case 2:
        return renderAttributeMapping();
      case 3:
        return renderTestStep();
      default:
        return null;
    }
  };

  return (
    <div style={{ maxWidth: 900, margin: '0 auto' }}>
      <Card>
        <Title level={2} style={{ textAlign: 'center', marginBottom: 32 }}>
          Active Directory Sync Configuration
        </Title>

        <Steps
          current={currentStep}
          items={steps}
          style={{ marginBottom: 32 }}
        />

        <Form
          form={form}
          layout="vertical"
          initialValues={config}
          onValuesChange={(_, allValues) => setConfig(prev => ({ ...prev, ...allValues }))}
        >
          {/* Hidden fields for group selection */}
          <Form.Item name="entra_group_id" hidden>
            <Input />
          </Form.Item>
          <Form.Item name="entra_group_name" hidden>
            <Input />
          </Form.Item>
          
          {renderStepContent()}
        </Form>

        <div style={{ marginTop: 24, textAlign: 'right' }}>
          <Space>
            {onCancel && (
              <Button onClick={() => {
                clearStoredState();
                onCancel();
              }}>Cancel</Button>
            )}
            
            {currentStep > 0 && (
              <Button onClick={handlePrev}>Previous</Button>
            )}
            
            {currentStep < steps.length - 1 && (
              <Button type="primary" onClick={handleNext}>
                Next
              </Button>
            )}
            
            {currentStep === steps.length - 1 && (
              <Button
                type="primary"
                onClick={handleFinish}
                loading={isSaving}
                disabled={testResult ? (!testResult.success || !testResult.connected) : false}
              >
                Save Configuration
              </Button>
            )}
          </Space>
        </div>
      </Card>
    </div>
  );
};

export default ADSyncWizard;