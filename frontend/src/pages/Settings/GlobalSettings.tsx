import React, { useState } from 'react';
import {
  Card,
  Form,
  Input,
  InputNumber,
  Switch,
  Button,
  Space,
  Typography,
  message,
  Spin,
  Select,
  Alert,
  Row,
  Col
} from 'antd';
import {
  SaveOutlined,
  ReloadOutlined,
  SettingOutlined,
  GlobalOutlined,
  SecurityScanOutlined,
  FileTextOutlined
} from '@ant-design/icons';
import { useQuery, useMutation, useQueryClient } from '@tanstack/react-query';
import apiService from '../../services/api';

const { Title, Text } = Typography;
const { Option } = Select;

// Commented out unused interface
// interface GlobalConfigData {
//   server: {
//     endpoint: string;
//     timeout_seconds: number;
//     retry_attempts: number;
//     tls_verify: boolean;
//     port: number;
//     protocol: string;
//   };
//   twofa: {
//     enabled: boolean;
//     enforcement_mode: string;
//     require_for_rdp: boolean;
//   };
//   offline: {
//     enabled: boolean;
//     cache_duration_hours: number;
//     max_cached_codes: number;
//   };
//   logging: {
//     level: string;
//     local_file: string;
//     send_to_server: boolean;
//     buffer_size: number;
//   };
// }

export const GlobalSettings: React.FC = () => {
  const [form] = Form.useForm();
  const [hasChanges, setHasChanges] = useState(false);
  const queryClient = useQueryClient();

  const { data: globalConfig, isLoading } = useQuery({
    queryKey: ['global-settings'],
    queryFn: apiService.getGlobalSettings,
  });

  const updateGlobalSettingsMutation = useMutation({
    mutationFn: apiService.updateGlobalSettings,
    onSuccess: () => {
      queryClient.invalidateQueries({ queryKey: ['global-settings'] });
      message.success('Global settings updated successfully');
      setHasChanges(false);
    },
    onError: (error: any) => {
      message.error(`Failed to update settings: ${error.message}`);
    },
  });

  const handleSave = async () => {
    try {
      const values = await form.validateFields();
      updateGlobalSettingsMutation.mutate(values);
    } catch (error) {
      console.error('Form validation failed:', error);
    }
  };

  const handleReset = () => {
    form.setFieldsValue(globalConfig);
    setHasChanges(false);
  };

  const handleFormChange = () => {
    setHasChanges(true);
  };

  React.useEffect(() => {
    if (globalConfig) {
      form.setFieldsValue(globalConfig);
    }
  }, [globalConfig, form]);

  if (isLoading) {
    return (
      <div style={{ textAlign: 'center', padding: '50px' }}>
        <Spin size="large" />
        <div style={{ marginTop: 16 }}>
          <Text>Loading global settings...</Text>
        </div>
      </div>
    );
  }

  return (
    <div style={{ padding: '24px', maxWidth: '1200px', margin: '0 auto' }}>
      <div style={{ marginBottom: '24px', display: 'flex', justifyContent: 'space-between', alignItems: 'center' }}>
        <div>
          <Title level={2} style={{ margin: 0, display: 'flex', alignItems: 'center' }}>
            <SettingOutlined style={{ marginRight: '8px', color: '#1890ff' }} />
            Global Settings
          </Title>
          <Text type="secondary">
            Configure system-wide settings that apply to all machines
          </Text>
        </div>
        
        <Space>
          <Button 
            icon={<ReloadOutlined />}
            onClick={handleReset}
            disabled={!hasChanges}
          >
            Reset Changes
          </Button>
          <Button
            type="primary"
            icon={<SaveOutlined />}
            onClick={handleSave}
            loading={updateGlobalSettingsMutation.isPending}
            disabled={!hasChanges}
          >
            Save Changes
          </Button>
        </Space>
      </div>

      {hasChanges && (
        <Alert
          message="You have unsaved changes"
          description="Remember to save your changes before navigating away from this page."
          type="warning"
          showIcon
          style={{ marginBottom: '24px' }}
        />
      )}

      <Form
        form={form}
        layout="vertical"
        onValuesChange={handleFormChange}
        style={{ width: '100%' }}
      >
        <Row gutter={24}>
          <Col xs={24} lg={12}>
            {/* Server Configuration */}
            <Card 
              title={
                <Space>
                  <GlobalOutlined style={{ color: '#1890ff' }} />
                  Server Configuration
                </Space>
              }
              style={{ marginBottom: '24px' }}
            >
              <Form.Item
                label="Server Endpoint"
                name={['server', 'endpoint']}
                rules={[
                  { required: true, message: 'Server endpoint is required' },
                  { type: 'url', message: 'Please enter a valid URL' }
                ]}
              >
                <Input placeholder="https://localhost:8443/api/v1" />
              </Form.Item>

              <Row gutter={16}>
                <Col span={12}>
                  <Form.Item
                    label="Protocol"
                    name={['server', 'protocol']}
                    rules={[{ required: true, message: 'Protocol is required' }]}
                  >
                    <Select>
                      <Option value="https">HTTPS</Option>
                      <Option value="http">HTTP</Option>
                    </Select>
                  </Form.Item>
                </Col>
                <Col span={12}>
                  <Form.Item
                    label="Port"
                    name={['server', 'port']}
                    rules={[
                      { required: true, message: 'Port is required' },
                      { type: 'number', min: 1, max: 65535, message: 'Port must be between 1 and 65535' }
                    ]}
                  >
                    <InputNumber style={{ width: '100%' }} placeholder="8443" />
                  </Form.Item>
                </Col>
              </Row>

              <Row gutter={16}>
                <Col span={12}>
                  <Form.Item
                    label="Timeout (seconds)"
                    name={['server', 'timeout_seconds']}
                    rules={[
                      { required: true, message: 'Timeout is required' },
                      { type: 'number', min: 1, max: 300, message: 'Timeout must be between 1 and 300 seconds' }
                    ]}
                  >
                    <InputNumber style={{ width: '100%' }} placeholder="30" />
                  </Form.Item>
                </Col>
                <Col span={12}>
                  <Form.Item
                    label="Retry Attempts"
                    name={['server', 'retry_attempts']}
                    rules={[
                      { required: true, message: 'Retry attempts is required' },
                      { type: 'number', min: 0, max: 10, message: 'Retry attempts must be between 0 and 10' }
                    ]}
                  >
                    <InputNumber style={{ width: '100%' }} placeholder="3" />
                  </Form.Item>
                </Col>
              </Row>

              <Form.Item
                label="TLS Certificate Verification"
                name={['server', 'tls_verify']}
                valuePropName="checked"
              >
                <Switch 
                  checkedChildren="Enabled" 
                  unCheckedChildren="Disabled"
                />
              </Form.Item>
            </Card>

            {/* 2FA Configuration */}
            <Card 
              title={
                <Space>
                  <SecurityScanOutlined style={{ color: '#52c41a' }} />
                  Two-Factor Authentication
                </Space>
              }
              style={{ marginBottom: '24px' }}
            >
              <Form.Item
                label="Enable 2FA"
                name={['twofa', 'enabled']}
                valuePropName="checked"
              >
                <Switch 
                  checkedChildren="Enabled" 
                  unCheckedChildren="Disabled"
                />
              </Form.Item>

              <Form.Item
                label="Enforcement Mode"
                name={['twofa', 'enforcement_mode']}
                rules={[{ required: true, message: 'Enforcement mode is required' }]}
              >
                <Select placeholder="Select enforcement mode">
                  <Option value="all_users">All Users</Option>
                  <Option value="registered_only">Registered Users Only</Option>
                  <Option value="rdp_only">RDP Only</Option>
                </Select>
              </Form.Item>

              <Form.Item
                label="Require for RDP"
                name={['twofa', 'require_for_rdp']}
                valuePropName="checked"
              >
                <Switch 
                  checkedChildren="Required" 
                  unCheckedChildren="Optional"
                />
              </Form.Item>
            </Card>
          </Col>

          <Col xs={24} lg={12}>
            {/* Offline Configuration */}
            <Card 
              title={
                <Space>
                  <SecurityScanOutlined style={{ color: '#faad14' }} />
                  Offline Caching
                </Space>
              }
              style={{ marginBottom: '24px' }}
            >
              <Form.Item
                label="Enable Offline Caching"
                name={['offline', 'enabled']}
                valuePropName="checked"
              >
                <Switch 
                  checkedChildren="Enabled" 
                  unCheckedChildren="Disabled"
                />
              </Form.Item>

              <Form.Item
                label="Cache Duration (hours)"
                name={['offline', 'cache_duration_hours']}
                rules={[
                  { required: true, message: 'Cache duration is required' },
                  { type: 'number', min: 1, max: 168, message: 'Duration must be between 1 and 168 hours (1 week)' }
                ]}
              >
                <InputNumber style={{ width: '100%' }} placeholder="72" />
              </Form.Item>

              <Form.Item
                label="Max Cached Codes"
                name={['offline', 'max_cached_codes']}
                rules={[
                  { required: true, message: 'Max cached codes is required' },
                  { type: 'number', min: 1, max: 1000, message: 'Must be between 1 and 1000' }
                ]}
              >
                <InputNumber style={{ width: '100%' }} placeholder="50" />
              </Form.Item>
            </Card>

            {/* Logging Configuration */}
            <Card 
              title={
                <Space>
                  <FileTextOutlined style={{ color: '#722ed1' }} />
                  Logging Configuration
                </Space>
              }
            >
              <Form.Item
                label="Log Level"
                name={['logging', 'level']}
                rules={[{ required: true, message: 'Log level is required' }]}
              >
                <Select placeholder="Select log level">
                  <Option value="debug">Debug</Option>
                  <Option value="info">Info</Option>
                  <Option value="warn">Warning</Option>
                  <Option value="error">Error</Option>
                </Select>
              </Form.Item>

              <Form.Item
                label="Local Log File Path"
                name={['logging', 'local_file']}
                rules={[{ required: true, message: 'Log file path is required' }]}
              >
                <Input placeholder="C:\ProgramData\YourCompany\2FA\logs\credprov.log" />
              </Form.Item>

              <Form.Item
                label="Send Logs to Server"
                name={['logging', 'send_to_server']}
                valuePropName="checked"
              >
                <Switch 
                  checkedChildren="Enabled" 
                  unCheckedChildren="Disabled"
                />
              </Form.Item>

              <Form.Item
                label="Log Buffer Size"
                name={['logging', 'buffer_size']}
                rules={[
                  { required: true, message: 'Buffer size is required' },
                  { type: 'number', min: 1, max: 1000, message: 'Buffer size must be between 1 and 1000' }
                ]}
              >
                <InputNumber style={{ width: '100%' }} placeholder="100" />
              </Form.Item>
            </Card>
          </Col>
        </Row>
      </Form>
    </div>
  );
};