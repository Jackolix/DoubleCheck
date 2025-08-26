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
  Row,
  Col,
  Tag,
  Table,
  Tabs,
  Divider,
  Alert,
  Badge,
  Tooltip
} from 'antd';
import {
  ArrowLeftOutlined,
  SaveOutlined,
  ReloadOutlined,
  DesktopOutlined,
  SettingOutlined,
  HistoryOutlined,
  SecurityScanOutlined,
  FileTextOutlined,
  GlobalOutlined,
  WifiOutlined,
  DisconnectOutlined
} from '@ant-design/icons';
import { useParams, useNavigate } from 'react-router-dom';
import { useQuery, useMutation, useQueryClient } from '@tanstack/react-query';
import { format, formatDistance } from 'date-fns';
import type { Machine } from '../../types/api';
import apiService from '../../services/api';

const { Title, Text } = Typography;
const { Option } = Select;
const { TabPane } = Tabs;

interface MachineConfigData {
  server: {
    endpoint: string;
  };
  twofa: {
    enabled: boolean;
    enforcement_mode: string;
    require_for_rdp: boolean;
  };
  offline: {
    enabled: boolean;
    cache_duration_hours: number;
  };
  logging: {
    level: string;
    local_file: string;
    send_to_server: boolean;
    buffer_size: number;
  };
}

// Commented out unused interface
// interface MachineLog {
//   id: string;
//   timestamp: string;
//   level: string;
//   message: string;
//   component: string;
// }

export const MachineDetails: React.FC = () => {
  const { id } = useParams<{ id: string }>();
  const navigate = useNavigate();
  const [form] = Form.useForm();
  const [hasChanges, setHasChanges] = useState(false);
  const [activeTab, setActiveTab] = useState('info');
  const [customConfigEnabled, setCustomConfigEnabled] = useState(false);
  const queryClient = useQueryClient();

  const { data: machine, isLoading: machineLoading, error: machineError } = useQuery({
    queryKey: ['machine', id],
    queryFn: () => apiService.getMachineById(id!),
    enabled: !!id,
  });

  const { data: machineConfig, isLoading: configLoading } = useQuery({
    queryKey: ['machine-config', id],
    queryFn: () => apiService.getMachineConfig(id!),
    enabled: !!id,
  });

  const { data: machineLogs, isLoading: logsLoading } = useQuery({
    queryKey: ['machine-logs', id],
    queryFn: () => apiService.getMachineLogs(id!),
    enabled: !!id && activeTab === 'logs',
  });

  const updateMachineConfigMutation = useMutation({
    mutationFn: ({ machineId, config }: { machineId: string; config: MachineConfigData }) =>
      apiService.updateMachineConfig(machineId, config),
    onSuccess: () => {
      queryClient.invalidateQueries({ queryKey: ['machine-config', id] });
      message.success('Machine configuration updated successfully');
      setHasChanges(false);
    },
    onError: (error: any) => {
      message.error(`Failed to update configuration: ${error.message}`);
    },
  });

  const updateMachineMutation = useMutation({
    mutationFn: ({ machineId, updates }: { machineId: string; updates: Partial<Machine> }) =>
      apiService.updateMachine(machineId, updates),
    onSuccess: () => {
      queryClient.invalidateQueries({ queryKey: ['machine', id] });
      message.success('Machine updated successfully');
    },
    onError: (error: any) => {
      message.error(`Failed to update machine: ${error.message}`);
    },
  });

  const enableConfigMutation = useMutation({
    mutationFn: () => apiService.enableMachineConfig(id!),
    onSuccess: () => {
      queryClient.invalidateQueries({ queryKey: ['machine-config', id] });
      message.success('Custom configuration enabled');
      setCustomConfigEnabled(true);
    },
    onError: (error: any) => {
      message.error(`Failed to enable custom configuration: ${error.response?.data?.message || error.message}`);
    },
  });

  const disableConfigMutation = useMutation({
    mutationFn: () => apiService.disableMachineConfig(id!),
    onSuccess: () => {
      queryClient.invalidateQueries({ queryKey: ['machine-config', id] });
      message.success('Custom configuration disabled - using global configuration');
      setCustomConfigEnabled(false);
    },
    onError: (error: any) => {
      message.error(`Failed to disable custom configuration: ${error.response?.data?.message || error.message}`);
    },
  });

  const handleSaveConfig = async () => {
    try {
      const values = await form.validateFields();
      updateMachineConfigMutation.mutate({
        machineId: id!,
        config: values
      });
    } catch (error) {
      console.error('Form validation failed:', error);
    }
  };

  const handleResetConfig = () => {
    form.setFieldsValue(machineConfig);
    setHasChanges(false);
  };

  const handleFormChange = () => {
    setHasChanges(true);
  };

  const handleToggleStatus = () => {
    if (machine) {
      updateMachineMutation.mutate({
        machineId: id!,
        updates: { is_enabled: !machine.is_enabled }
      });
    }
  };

  const handleToggleCustomConfig = (enabled: boolean) => {
    if (enabled) {
      enableConfigMutation.mutate();
    } else {
      disableConfigMutation.mutate();
    }
  };

  React.useEffect(() => {
    if (machineConfig && activeTab === 'config') {
      form.setFieldsValue(machineConfig);
    }
  }, [machineConfig, form, activeTab]);

  const getStatusInfo = (machine: Machine) => {
    const now = new Date();
    const lastSeen = machine.last_seen ? new Date(machine.last_seen) : null;
    
    if (!machine.is_enabled) {
      return { status: 'disabled', color: 'default', text: 'Disabled' };
    }
    
    if (!lastSeen) {
      return { status: 'never', color: 'default', text: 'Never seen' };
    }

    const minutesAgo = (now.getTime() - lastSeen.getTime()) / (1000 * 60);
    
    if (minutesAgo < 30) {
      return { status: 'online', color: 'success', text: 'Online' };
    } else if (minutesAgo < 60) {
      return { status: 'recent', color: 'processing', text: 'Recent' };
    } else {
      return { status: 'offline', color: 'error', text: 'Offline' };
    }
  };

  const getRegistrationMethodColor = (method: string) => {
    switch (method) {
      case 'automatic': return 'green';
      case 'deploy_token': return 'blue';
      case 'manual_token': return 'orange';
      default: return 'default';
    }
  };

  const logColumns = [
    {
      title: 'Timestamp',
      dataIndex: 'timestamp',
      key: 'timestamp',
      width: 200,
      render: (timestamp: string) => (
        <Tooltip title={format(new Date(timestamp), 'PPpp')}>
          <Text style={{ fontSize: 12 }}>
            {format(new Date(timestamp), 'MM/dd HH:mm:ss')}
          </Text>
        </Tooltip>
      ),
    },
    {
      title: 'Level',
      dataIndex: 'level',
      key: 'level',
      width: 80,
      render: (level: string) => {
        const color = {
          error: 'red',
          warn: 'orange',
          info: 'blue',
          debug: 'gray'
        }[level] || 'default';
        return <Tag color={color}>{level.toUpperCase()}</Tag>;
      },
    },
    {
      title: 'Component',
      dataIndex: 'component',
      key: 'component',
      width: 120,
      render: (component: string) => (
        <Text type="secondary" style={{ fontSize: 11 }}>
          {component}
        </Text>
      ),
    },
    {
      title: 'Message',
      dataIndex: 'message',
      key: 'message',
      render: (message: string) => (
        <Text style={{ fontSize: 12, fontFamily: 'monospace' }}>
          {message}
        </Text>
      ),
    },
  ];

  if (machineLoading) {
    return (
      <div style={{ textAlign: 'center', padding: '50px' }}>
        <Spin size="large" />
        <div style={{ marginTop: 16 }}>
          <Text>Loading machine details...</Text>
        </div>
      </div>
    );
  }

  if (machineError) {
    return (
      <div style={{ textAlign: 'center', padding: '50px' }}>
        <Text type="danger">Error loading machine: {(machineError as Error).message}</Text>
        <br />
        <Text type="secondary">Machine ID: {id}</Text>
        <br />
        <Button onClick={() => navigate('/machines')} style={{ marginTop: '16px' }}>
          Back to Machines
        </Button>
      </div>
    );
  }

  if (!machine && !machineLoading) {
    return (
      <div style={{ textAlign: 'center', padding: '50px' }}>
        <Text type="secondary">Machine not found</Text>
        <br />
        <Text type="secondary">Machine ID: {id}</Text>
        <br />
        <Button onClick={() => navigate('/machines')} style={{ marginTop: '16px' }}>
          Back to Machines
        </Button>
      </div>
    );
  }

  const statusInfo = machine ? getStatusInfo(machine) : { status: 'offline', color: 'default', text: 'Unknown' };

  return (
    <div style={{ padding: '24px', maxWidth: '1400px', margin: '0 auto' }}>
      {/* Header */}
      <div style={{ marginBottom: '24px' }}>
        <Space style={{ marginBottom: '16px' }}>
          <Button 
            icon={<ArrowLeftOutlined />}
            onClick={() => navigate('/machines')}
          >
            Back to Machines
          </Button>
        </Space>
        
        <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'flex-start' }}>
          <div style={{ display: 'flex', alignItems: 'center' }}>
            <div style={{ position: 'relative', marginRight: '16px' }}>
              <DesktopOutlined 
                style={{ 
                  fontSize: 32,
                  color: machine?.is_enabled ? '#1890ff' : '#d9d9d9' 
                }}
              />
              <Badge
                dot
                status={statusInfo.status as any}
                style={{ position: 'absolute', top: -2, right: -2 }}
              />
            </div>
            <div>
              <Title level={2} style={{ margin: 0 }}>
                {machine?.hostname}
              </Title>
              <Space size="small">
                <Text type="secondary">
                  {machine?.machine_guid.substring(0, 8)}...{machine?.machine_guid.slice(-8)}
                </Text>
                <Tag color={statusInfo.color}>
                  {statusInfo.text}
                </Tag>
                <Tag color={getRegistrationMethodColor(machine?.registration_method || 'unknown')}>
                  {machine?.registration_method?.replace('_', ' ').toUpperCase()}
                </Tag>
              </Space>
            </div>
          </div>

          <Space>
            <Button 
              icon={machine?.is_enabled ? <DisconnectOutlined /> : <WifiOutlined />}
              onClick={handleToggleStatus}
              loading={updateMachineMutation.isPending}
            >
              {machine?.is_enabled ? 'Disable' : 'Enable'}
            </Button>
          </Space>
        </div>
      </div>

      <Tabs 
        activeKey={activeTab} 
        onChange={setActiveTab}
        style={{ minHeight: '600px' }}
      >
        <TabPane 
          tab={
            <Space>
              <DesktopOutlined />
              Machine Info
            </Space>
          } 
          key="info"
        >
          <Row gutter={24}>
            <Col xs={24} lg={12}>
              <Card title="Basic Information">
                <Row gutter={16}>
                  <Col span={8}>
                    <Text strong>Hostname:</Text>
                  </Col>
                  <Col span={16}>
                    <Text>{machine?.hostname}</Text>
                  </Col>
                </Row>
                <Divider style={{ margin: '12px 0' }} />
                
                <Row gutter={16}>
                  <Col span={8}>
                    <Text strong>IP Address:</Text>
                  </Col>
                  <Col span={16}>
                    <Text>{machine?.ip_address || 'N/A'}</Text>
                  </Col>
                </Row>
                <Divider style={{ margin: '12px 0' }} />
                
                <Row gutter={16}>
                  <Col span={8}>
                    <Text strong>OS Version:</Text>
                  </Col>
                  <Col span={16}>
                    <Text>{machine?.os_version || 'Unknown'}</Text>
                  </Col>
                </Row>
                <Divider style={{ margin: '12px 0' }} />
                
                <Row gutter={16}>
                  <Col span={8}>
                    <Text strong>Provider Version:</Text>
                  </Col>
                  <Col span={16}>
                    <Text>v{machine?.credential_provider_version || '0.0.0'}</Text>
                  </Col>
                </Row>
              </Card>
            </Col>
            
            <Col xs={24} lg={12}>
              <Card title="Status Information">
                <Row gutter={16}>
                  <Col span={8}>
                    <Text strong>Status:</Text>
                  </Col>
                  <Col span={16}>
                    <Tag color={statusInfo.color}>
                      {statusInfo.text}
                    </Tag>
                  </Col>
                </Row>
                <Divider style={{ margin: '12px 0' }} />
                
                <Row gutter={16}>
                  <Col span={8}>
                    <Text strong>Last Seen:</Text>
                  </Col>
                  <Col span={16}>
                    <Text>
                      {machine?.last_seen 
                        ? formatDistance(new Date(machine.last_seen), new Date(), { addSuffix: true })
                        : 'Never'
                      }
                    </Text>
                  </Col>
                </Row>
                <Divider style={{ margin: '12px 0' }} />
                
                <Row gutter={16}>
                  <Col span={8}>
                    <Text strong>Created:</Text>
                  </Col>
                  <Col span={16}>
                    <Text>
                      {format(new Date(machine?.created_at || new Date()), 'PPp')}
                    </Text>
                  </Col>
                </Row>
                <Divider style={{ margin: '12px 0' }} />
                
                <Row gutter={16}>
                  <Col span={8}>
                    <Text strong>Updated:</Text>
                  </Col>
                  <Col span={16}>
                    <Text>
                      {format(new Date(machine?.updated_at || new Date()), 'PPp')}
                    </Text>
                  </Col>
                </Row>
              </Card>
            </Col>
          </Row>
        </TabPane>

        <TabPane 
          tab={
            <Space>
              <SettingOutlined />
              Configuration
              {hasChanges && <Badge dot />}
            </Space>
          } 
          key="config"
        >
          <div style={{ marginBottom: '24px' }}>
            <div style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'flex-start', marginBottom: '16px' }}>
              <div>
                <Title level={4} style={{ margin: 0 }}>
                  Machine-Specific Configuration
                </Title>
                <Text type="secondary">
                  Override global settings for this specific machine
                </Text>
              </div>
              
              <Space>
                <Button 
                  icon={<ReloadOutlined />}
                  onClick={handleResetConfig}
                  disabled={!hasChanges || !customConfigEnabled}
                >
                  Reset Changes
                </Button>
                <Button
                  type="primary"
                  icon={<SaveOutlined />}
                  onClick={handleSaveConfig}
                  loading={updateMachineConfigMutation.isPending}
                  disabled={!hasChanges || !customConfigEnabled}
                >
                  Save Configuration
                </Button>
              </Space>
            </div>

            <div style={{ marginBottom: '16px' }}>
              <Space align="center">
                <Switch 
                  checked={customConfigEnabled}
                  onChange={handleToggleCustomConfig}
                  loading={enableConfigMutation.isPending || disableConfigMutation.isPending}
                />
                <Text strong>
                  {customConfigEnabled ? 'Custom Configuration Enabled' : 'Using Global Configuration'}
                </Text>
              </Space>
              <div style={{ marginTop: '8px' }}>
                <Text type="secondary" style={{ fontSize: '12px' }}>
                  {customConfigEnabled 
                    ? 'This machine will use its own custom configuration settings'
                    : 'This machine will use the global configuration template'
                  }
                </Text>
              </div>
            </div>
          </div>

          {hasChanges && (
            <Alert
              message="You have unsaved configuration changes"
              description="These changes will only affect this specific machine."
              type="warning"
              showIcon
              style={{ marginBottom: '24px' }}
            />
          )}

          {configLoading ? (
            <div style={{ textAlign: 'center', padding: '50px' }}>
              <Spin size="large" />
            </div>
          ) : (
            <Form
              form={form}
              layout="vertical"
              onValuesChange={handleFormChange}
              disabled={!customConfigEnabled}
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
                    
                    <div style={{ marginBottom: '16px' }}>
                      <Text type="secondary" style={{ fontSize: '12px' }}>
                        The endpoint URL should include protocol, host, port, and API path (e.g., https://server:8443/api/v1)
                      </Text>
                    </div>
                  </Card>

                  {/* 2FA Configuration */}
                  <Card 
                    title={
                      <Space>
                        <SecurityScanOutlined style={{ color: '#52c41a' }} />
                        Two-Factor Authentication
                      </Space>
                    }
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
          )}
        </TabPane>

        <TabPane 
          tab={
            <Space>
              <HistoryOutlined />
              Logs
            </Space>
          } 
          key="logs"
        >
          <Card 
            title="Machine Logs"
            extra={
              <Button 
                icon={<ReloadOutlined />}
                onClick={() => queryClient.invalidateQueries({ queryKey: ['machine-logs', id] })}
                loading={logsLoading}
              >
                Refresh
              </Button>
            }
          >
            {logsLoading ? (
              <div style={{ textAlign: 'center', padding: '50px' }}>
                <Spin size="large" />
              </div>
            ) : (
              <Table
                columns={logColumns}
                dataSource={machineLogs || []}
                rowKey="id"
                pagination={{
                  pageSize: 50,
                  showSizeChanger: true,
                  showQuickJumper: true,
                  showTotal: (total, range) =>
                    `${range[0]}-${range[1]} of ${total} log entries`,
                }}
                scroll={{ x: 800 }}
                size="small"
              />
            )}
          </Card>
        </TabPane>
      </Tabs>
    </div>
  );
};