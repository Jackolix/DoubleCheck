import React, { useState } from 'react';
import {
  Modal,
  Form,
  Input,
  Select,
  Button,
  Alert,
  Typography,
  Space,
  Card,
  Divider,
  message,
  Steps,
  Result
} from 'antd';
import {
  DesktopOutlined,
  KeyOutlined,
  ClockCircleOutlined,
  RobotOutlined,
  CopyOutlined,
  CheckCircleOutlined
} from '@ant-design/icons';
import { useMutation, useQueryClient } from '@tanstack/react-query';
import apiService from '../services/api';

const { Title, Text, Paragraph } = Typography;
const { Option } = Select;

interface MachineRegistrationModalProps {
  visible: boolean;
  onCancel: () => void;
}

interface RegistrationResult {
  success: boolean;
  client_secret?: string;
  machine_id?: string;
  error?: string;
  message?: string;
}

export const MachineRegistrationModal: React.FC<MachineRegistrationModalProps> = ({
  visible,
  onCancel,
}) => {
  const [form] = Form.useForm();
  const [currentStep, setCurrentStep] = useState(0);
  const [registrationMethod, setRegistrationMethod] = useState<string>('');
  const [registrationResult, setRegistrationResult] = useState<RegistrationResult | null>(null);
  const queryClient = useQueryClient();

  const registerMutation = useMutation({
    mutationFn: async (data: any) => {
      switch (registrationMethod) {
        case 'automatic':
          return apiService.registerMachineAutomatic(data);
        case 'deploy_token':
          return apiService.registerMachineWithDeployToken(data);
        case 'manual_token':
          return apiService.registerMachineWithManualToken(data);
        default:
          throw new Error('Invalid registration method');
      }
    },
    onSuccess: (data) => {
      setRegistrationResult(data);
      setCurrentStep(2);
      queryClient.invalidateQueries({ queryKey: ['machines'] });
    },
    onError: (error: any) => {
      const errorMessage = error.response?.data?.message || error.message || 'Registration failed';
      setRegistrationResult({
        success: false,
        error: errorMessage
      });
      setCurrentStep(2);
    },
  });

  const handleMethodSelect = (method: string) => {
    setRegistrationMethod(method);
    setCurrentStep(1);
  };

  const handleRegistration = async () => {
    try {
      const values = await form.validateFields();
      
      const baseData = {
        machine_guid: values.machine_guid,
        hostname: values.hostname,
        ip_address: values.ip_address,
        os_version: values.os_version,
        credential_provider_version: values.credential_provider_version
      };

      let registrationData;
      switch (registrationMethod) {
        case 'deploy_token':
          registrationData = {
            ...baseData,
            deploy_token: values.deploy_token
          };
          break;
        case 'manual_token':
          registrationData = {
            ...baseData,
            manual_token: values.manual_token
          };
          break;
        default:
          registrationData = baseData;
      }

      registerMutation.mutate(registrationData);
    } catch (error) {
      console.error('Form validation failed:', error);
    }
  };

  const handleModalClose = () => {
    form.resetFields();
    setCurrentStep(0);
    setRegistrationMethod('');
    setRegistrationResult(null);
    onCancel();
  };

  const copyToClipboard = (text: string) => {
    navigator.clipboard.writeText(text).then(() => {
      message.success('Copied to clipboard');
    });
  };

  const renderMethodSelection = () => (
    <div style={{ padding: '20px 0' }}>
      <Title level={4} style={{ textAlign: 'center', marginBottom: 24 }}>
        Choose Registration Method
      </Title>
      
      <Space direction="vertical" size={16} style={{ width: '100%' }}>
        <Card
          hoverable
          onClick={() => handleMethodSelect('automatic')}
          style={{ cursor: 'pointer' }}
        >
          <Space>
            <RobotOutlined style={{ fontSize: 24, color: '#52c41a' }} />
            <div>
              <Text strong>Automatic Registration</Text>
              <br />
              <Text type="secondary" style={{ fontSize: 12 }}>
                Machines register automatically without tokens (if enabled)
              </Text>
            </div>
          </Space>
        </Card>

        <Card
          hoverable
          onClick={() => handleMethodSelect('deploy_token')}
          style={{ cursor: 'pointer' }}
        >
          <Space>
            <KeyOutlined style={{ fontSize: 24, color: '#1890ff' }} />
            <div>
              <Text strong>Deploy Token</Text>
              <br />
              <Text type="secondary" style={{ fontSize: 12 }}>
                Use a deploy token for mass deployment via GPO/Intune
              </Text>
            </div>
          </Space>
        </Card>

        <Card
          hoverable
          onClick={() => handleMethodSelect('manual_token')}
          style={{ cursor: 'pointer' }}
        >
          <Space>
            <ClockCircleOutlined style={{ fontSize: 24, color: '#faad14' }} />
            <div>
              <Text strong>Manual Token</Text>
              <br />
              <Text type="secondary" style={{ fontSize: 12 }}>
                Use a single-use token for specific machine registration
              </Text>
            </div>
          </Space>
        </Card>
      </Space>
    </div>
  );

  const renderRegistrationForm = () => (
    <Form
      form={form}
      layout="vertical"
      style={{ marginTop: 20 }}
    >
      <Alert
        message={`Registration Method: ${registrationMethod.replace('_', ' ').toUpperCase()}`}
        type="info"
        showIcon
        style={{ marginBottom: 24 }}
      />

      {registrationMethod === 'deploy_token' && (
        <Form.Item
          label="Deploy Token"
          name="deploy_token"
          rules={[
            { required: true, message: 'Deploy token is required' },
            { 
              pattern: /^dt_[a-zA-Z0-9]+$/,
              message: 'Deploy token must start with "dt_"'
            }
          ]}
        >
          <Input.Password placeholder="dt_..." />
        </Form.Item>
      )}

      {registrationMethod === 'manual_token' && (
        <Form.Item
          label="Manual Token"
          name="manual_token"
          rules={[
            { required: true, message: 'Manual token is required' },
            { 
              pattern: /^mt_[a-zA-Z0-9]+$/,
              message: 'Manual token must start with "mt_"'
            }
          ]}
        >
          <Input.Password placeholder="mt_..." />
        </Form.Item>
      )}

      <Divider>Machine Information</Divider>

      <Form.Item
        label="Machine GUID"
        name="machine_guid"
        rules={[
          { required: true, message: 'Machine GUID is required' },
          { 
            pattern: /^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$/,
            message: 'Please enter a valid GUID format'
          }
        ]}
      >
        <Input placeholder="a1b2c3d4-e5f6-7890-abcd-ef1234567890" />
      </Form.Item>

      <Form.Item
        label="Hostname"
        name="hostname"
        rules={[{ required: true, message: 'Hostname is required' }]}
      >
        <Input placeholder="WORKSTATION-001" />
      </Form.Item>

      <Form.Item
        label="IP Address"
        name="ip_address"
      >
        <Input placeholder="192.168.1.100" />
      </Form.Item>

      <Form.Item
        label="OS Version"
        name="os_version"
      >
        <Select placeholder="Select OS version">
          <Option value="Windows 10">Windows 10</Option>
          <Option value="Windows 11">Windows 11</Option>
          <Option value="Windows Server 2019">Windows Server 2019</Option>
          <Option value="Windows Server 2022">Windows Server 2022</Option>
        </Select>
      </Form.Item>

      <Form.Item
        label="Credential Provider Version"
        name="credential_provider_version"
      >
        <Input placeholder="3.0.0" />
      </Form.Item>
    </Form>
  );

  const renderResult = () => {
    if (!registrationResult) return null;

    if (registrationResult.success) {
      return (
        <Result
          icon={<CheckCircleOutlined style={{ color: '#52c41a' }} />}
          title="Machine Registered Successfully"
          subTitle={`Machine ID: ${registrationResult.machine_id}`}
          extra={[
            registrationResult.client_secret && (
              <div key="secret" style={{ marginTop: 16 }}>
                <Alert
                  message="Important: Save the client secret!"
                  description="This client secret will not be shown again. Make sure to save it securely."
                  type="warning"
                  showIcon
                  style={{ marginBottom: 16 }}
                />
                <div style={{ 
                  padding: '12px', 
                  backgroundColor: '#f6f6f6', 
                  borderRadius: '6px',
                  border: '1px solid #d9d9d9',
                  marginBottom: '12px'
                }}>
                  <Text code style={{ fontSize: '14px', wordBreak: 'break-all' }}>
                    {registrationResult.client_secret}
                  </Text>
                </div>
                <Button
                  icon={<CopyOutlined />}
                  onClick={() => copyToClipboard(registrationResult.client_secret!)}
                >
                  Copy Client Secret
                </Button>
              </div>
            )
          ]}
        />
      );
    } else {
      return (
        <Result
          status="error"
          title="Registration Failed"
          subTitle={registrationResult.message || registrationResult.error}
          extra={[
            <Button key="retry" onClick={() => setCurrentStep(1)}>
              Try Again
            </Button>
          ]}
        />
      );
    }
  };

  const steps = [
    {
      title: 'Method',
      description: 'Choose registration method',
      icon: <DesktopOutlined />
    },
    {
      title: 'Details',
      description: 'Enter machine details',
      icon: <KeyOutlined />
    },
    {
      title: 'Result',
      description: 'Registration result',
      icon: <CheckCircleOutlined />
    }
  ];

  return (
    <Modal
      title="Register New Machine"
      open={visible}
      onCancel={handleModalClose}
      width={700}
      footer={
        currentStep === 0 ? null :
        currentStep === 1 ? [
          <Button key="back" onClick={() => setCurrentStep(0)}>
            Back
          </Button>,
          <Button
            key="register"
            type="primary"
            onClick={handleRegistration}
            loading={registerMutation.isPending}
          >
            Register Machine
          </Button>
        ] : [
          <Button key="close" type="primary" onClick={handleModalClose}>
            Close
          </Button>
        ]
      }
    >
      <Steps
        current={currentStep}
        items={steps}
        style={{ marginBottom: 24 }}
      />

      {currentStep === 0 && renderMethodSelection()}
      {currentStep === 1 && renderRegistrationForm()}
      {currentStep === 2 && renderResult()}
    </Modal>
  );
};