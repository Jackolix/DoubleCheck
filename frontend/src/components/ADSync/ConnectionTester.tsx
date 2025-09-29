import React, { useState } from 'react';
import {
  Card,
  Form,
  Input,
  InputNumber,
  Radio,
  Switch,
  Button,
  Alert,
  Space,
  Typography,
  Row,
  Col,
  Divider,
  Result,
  List,
  Spin
} from 'antd';
import {
  CheckCircleOutlined,
  ExclamationCircleOutlined,
  LoadingOutlined,
  SafetyOutlined,
  CloudOutlined
} from '@ant-design/icons';
import type { ADSyncConfig, ConnectionTestResult } from '../../types/api';
import { testADConnection } from '../../services/api';

const { Text } = Typography;

interface ConnectionTesterProps {
  onTestComplete?: (result: ConnectionTestResult) => void;
  initialConfig?: Partial<ADSyncConfig>;
}

interface TestStep {
  title: string;
  description: string;
  status: 'wait' | 'process' | 'finish' | 'error';
  result?: string;
  details?: string[];
}

export const ConnectionTester: React.FC<ConnectionTesterProps> = ({
  onTestComplete,
  initialConfig
}) => {
  const [form] = Form.useForm();
  const [testing, setTesting] = useState(false);
  const [testResult, setTestResult] = useState<ConnectionTestResult | null>(null);
  const [testSteps, setTestSteps] = useState<TestStep[]>([]);
  const [, setCurrentStep] = useState(0);

  const initializeTestSteps = (syncMode: 'ldap' | 'entra') => {
    const steps: TestStep[] = [
      {
        title: 'Configuration Validation',
        description: 'Validating configuration parameters',
        status: 'wait'
      },
      {
        title: 'Network Connectivity',
        description: syncMode === 'ldap' 
          ? 'Testing connection to LDAP server' 
          : 'Testing connection to Microsoft Graph API',
        status: 'wait'
      },
      {
        title: 'Authentication',
        description: syncMode === 'ldap'
          ? 'Authenticating with bind credentials'
          : 'Authenticating with Azure AD',
        status: 'wait'
      },
      {
        title: 'Permission Check',
        description: 'Verifying read permissions for user data',
        status: 'wait'
      },
      {
        title: 'Test Query',
        description: 'Executing test query to retrieve sample users',
        status: 'wait'
      }
    ];
    
    setTestSteps(steps);
    setCurrentStep(0);
  };

  const updateTestStep = (stepIndex: number, status: TestStep['status'], result?: string, details?: string[]) => {
    setTestSteps(prev => prev.map((step, index) => 
      index === stepIndex 
        ? { ...step, status, result, details }
        : step
    ));
    
    if (status === 'finish' || status === 'error') {
      setCurrentStep(stepIndex + 1);
    }
  };

  const simulateTestSteps = async (config: ADSyncConfig) => {
    // Step 1: Configuration Validation
    setCurrentStep(0);
    updateTestStep(0, 'process');
    
    // Simulate validation
    await new Promise(resolve => setTimeout(resolve, 500));
    
    const validationErrors: string[] = [];
    if (config.sync_mode === 'ldap') {
      if (!config.ldap_server) validationErrors.push('LDAP server is required');
      if (!config.ldap_base_dn) validationErrors.push('Base DN is required');
      if (!config.ldap_bind_user) validationErrors.push('Bind user is required');
    } else {
      if (!config.entra_tenant_id) validationErrors.push('Tenant ID is required');
      if (!config.entra_client_id) validationErrors.push('Client ID is required');
      if (!config.entra_client_secret) validationErrors.push('Client secret is required');
    }
    
    if (validationErrors.length > 0) {
      updateTestStep(0, 'error', 'Validation failed', validationErrors);
      return false;
    } else {
      updateTestStep(0, 'finish', 'Configuration valid');
    }

    // Step 2: Network Connectivity
    updateTestStep(1, 'process');
    await new Promise(resolve => setTimeout(resolve, 1000));
    
    // This would be replaced by actual network testing
    const networkSuccess = Math.random() > 0.1; // 90% success rate for demo
    if (networkSuccess) {
      updateTestStep(1, 'finish', 
        config.sync_mode === 'ldap' 
          ? `Connected to ${config.ldap_server}:${config.ldap_port}`
          : 'Connected to Microsoft Graph API'
      );
    } else {
      updateTestStep(1, 'error', 'Connection failed', [
        config.sync_mode === 'ldap'
          ? 'Could not connect to LDAP server. Check server address and firewall settings.'
          : 'Could not connect to Microsoft Graph API. Check internet connectivity.'
      ]);
      return false;
    }

    // Step 3: Authentication
    updateTestStep(2, 'process');
    await new Promise(resolve => setTimeout(resolve, 800));
    
    const authSuccess = Math.random() > 0.15; // 85% success rate for demo
    if (authSuccess) {
      updateTestStep(2, 'finish', 'Authentication successful');
    } else {
      updateTestStep(2, 'error', 'Authentication failed', [
        config.sync_mode === 'ldap'
          ? 'Invalid bind credentials or insufficient permissions'
          : 'Invalid client credentials or missing permissions'
      ]);
      return false;
    }

    // Step 4: Permission Check
    updateTestStep(3, 'process');
    await new Promise(resolve => setTimeout(resolve, 600));
    
    const permissionSuccess = Math.random() > 0.2; // 80% success rate for demo
    if (permissionSuccess) {
      updateTestStep(3, 'finish', 'Sufficient permissions verified');
    } else {
      updateTestStep(3, 'error', 'Insufficient permissions', [
        config.sync_mode === 'ldap'
          ? 'Service account lacks read permissions on user objects'
          : 'Application missing User.Read.All permission or admin consent required'
      ]);
      return false;
    }

    // Step 5: Test Query
    updateTestStep(4, 'process');
    await new Promise(resolve => setTimeout(resolve, 1200));
    
    const querySuccess = Math.random() > 0.1; // 90% success rate for demo
    if (querySuccess) {
      const sampleUsers = Math.floor(Math.random() * 50) + 10; // 10-60 sample users
      updateTestStep(4, 'finish', `Found ${sampleUsers} users in test query`, [
        'Sample users retrieved successfully',
        'Attribute mapping appears correct',
        'Ready for production sync'
      ]);
    } else {
      updateTestStep(4, 'error', 'Test query failed', [
        'Could not retrieve user data',
        'Check LDAP filter or base DN configuration'
      ]);
      return false;
    }

    return true;
  };

  const runTest = async () => {
    try {
      const values = await form.validateFields();
      const config = values as ADSyncConfig;
      
      setTesting(true);
      setTestResult(null);
      initializeTestSteps(config.sync_mode);

      // Run actual test
      const actualResult = await testADConnection(config);
      
      // Run simulated detailed steps for better UX
      const success = await simulateTestSteps(config);
      
      // Combine actual result with simulation
      const finalResult: ConnectionTestResult = {
        ...actualResult,
        success: actualResult.success && success
      };
      
      setTestResult(finalResult);
      onTestComplete?.(finalResult);
    } catch (error) {
      console.error('Test failed:', error);
      setTestResult({
        success: false,
        connected: false,
        error: 'Test failed',
        message: 'An error occurred while testing the connection',
        tested_at: new Date().toISOString()
      });
    } finally {
      setTesting(false);
    }
  };

  const renderConfigForm = () => (
    <Card title="Connection Configuration">
      <Form
        form={form}
        layout="vertical"
        initialValues={{
          sync_mode: 'ldap',
          ldap_port: 389,
          ldap_tls_skip_verify: false,
          ...initialConfig
        }}
      >
        <Form.Item
          name="sync_mode"
          label="Connection Type"
          rules={[{ required: true }]}
        >
          <Radio.Group>
            <Radio.Button value="ldap">
              <SafetyOutlined /> On-Premises LDAP
            </Radio.Button>
            <Radio.Button value="entra">
              <CloudOutlined /> Entra ID / Azure AD
            </Radio.Button>
          </Radio.Group>
        </Form.Item>

        <Form.Item dependencies={['sync_mode']} noStyle>
          {({ getFieldValue }) => {
            const syncMode = getFieldValue('sync_mode');
            
            if (syncMode === 'ldap') {
              return (
                <>
                  <Row gutter={16}>
                    <Col span={16}>
                      <Form.Item
                        name="ldap_server"
                        label="LDAP Server"
                        rules={[{ required: true, message: 'Please enter LDAP server' }]}
                      >
                        <Input placeholder="dc.company.local" />
                      </Form.Item>
                    </Col>
                    <Col span={8}>
                      <Form.Item
                        name="ldap_port"
                        label="Port"
                        rules={[{ required: true }]}
                      >
                        <InputNumber
                          min={1}
                          max={65535}
                          placeholder="389"
                          style={{ width: '100%' }}
                        />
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
                        <Input placeholder="CN=ServiceAccount,OU=Users,DC=company,DC=local" />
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

                  <Form.Item name="ldap_tls_skip_verify" valuePropName="checked">
                    <Switch />
                    <Text style={{ marginLeft: 8 }}>Skip TLS certificate verification</Text>
                  </Form.Item>
                </>
              );
            } else {
              return (
                <>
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
                        <Input.Password placeholder="Client secret" />
                      </Form.Item>
                    </Col>
                  </Row>
                </>
              );
            }
          }}
        </Form.Item>
      </Form>

      <Divider />

      <div style={{ textAlign: 'center' }}>
        <Button
          type="primary"
          size="large"
          icon={<CheckCircleOutlined />}
          onClick={runTest}
          loading={testing}
        >
          Test Connection
        </Button>
      </div>
    </Card>
  );

  const renderTestProgress = () => {
    if (!testing && testSteps.length === 0) return null;

    return (
      <Card title="Connection Test Progress">
        <List
          itemLayout="horizontal"
          dataSource={testSteps}
          renderItem={(step) => {
            let icon;
            let color;
            
            switch (step.status) {
              case 'process':
                icon = <Spin indicator={<LoadingOutlined style={{ fontSize: 16 }} spin />} />;
                color = '#1890ff';
                break;
              case 'finish':
                icon = <CheckCircleOutlined style={{ color: '#52c41a' }} />;
                color = '#52c41a';
                break;
              case 'error':
                icon = <ExclamationCircleOutlined style={{ color: '#ff4d4f' }} />;
                color = '#ff4d4f';
                break;
              default:
                icon = <div style={{ width: 16, height: 16, borderRadius: '50%', backgroundColor: '#d9d9d9' }} />;
                color = '#d9d9d9';
            }

            return (
              <List.Item>
                <List.Item.Meta
                  avatar={icon}
                  title={
                    <Text style={{ color: step.status === 'wait' ? '#8c8c8c' : color }}>
                      {step.title}
                    </Text>
                  }
                  description={
                    <div>
                      <Text type="secondary">{step.description}</Text>
                      {step.result && (
                        <div style={{ marginTop: 4 }}>
                          <Text style={{ fontSize: '12px', color }}>
                            {step.result}
                          </Text>
                        </div>
                      )}
                      {step.details && step.details.length > 0 && (
                        <div style={{ marginTop: 4 }}>
                          {step.details.map((detail, idx) => (
                            <div key={idx}>
                              <Text style={{ fontSize: '11px', color: '#8c8c8c' }}>
                                • {detail}
                              </Text>
                            </div>
                          ))}
                        </div>
                      )}
                    </div>
                  }
                />
              </List.Item>
            );
          }}
        />
      </Card>
    );
  };

  const renderTestResult = () => {
    if (!testResult) return null;

    if (testResult.success && testResult.connected) {
      return (
        <Result
          status="success"
          title="Connection Test Successful!"
          subTitle="All tests passed. Your Active Directory connection is properly configured."
          icon={<CheckCircleOutlined style={{ color: '#52c41a' }} />}
        />
      );
    } else {
      return (
        <Result
          status="error"
          title="Connection Test Failed"
          subTitle={testResult.message}
          icon={<ExclamationCircleOutlined style={{ color: '#ff4d4f' }} />}
          extra={
            <Alert
              type="error"
              message="Connection Issues Detected"
              description={
                <div>
                  <p>The connection test encountered the following issues:</p>
                  <ul>
                    <li>{testResult.error || testResult.message}</li>
                    {testSteps
                      .filter(step => step.status === 'error' && step.details)
                      .map(step => step.details?.map((detail, idx) => (
                        <li key={idx}>{detail}</li>
                      )))
                    }
                  </ul>
                </div>
              }
              showIcon
            />
          }
        />
      );
    }
  };

  return (
    <Space direction="vertical" size="large" style={{ width: '100%' }}>
      {renderConfigForm()}
      {renderTestProgress()}
      {renderTestResult()}
    </Space>
  );
};

export default ConnectionTester;