import React, { useState } from 'react';
import {
  Modal,
  Steps,
  Form,
  Input,
  Button,
  Space,
  Typography,
  Card,
  Radio,
  Select,
  Alert,
  Spin,
  QRCode,
  message,
  Divider
} from 'antd';
import {
  MobileOutlined,
  QrcodeOutlined,
  SecurityScanOutlined,
  KeyOutlined,
  SafetyCertificateOutlined
} from '@ant-design/icons';
import { useMutation } from '@tanstack/react-query';
import apiService from '../services/api';
import type { TOTPSetupResponse } from '../types/api';

const { Title, Text, Paragraph } = Typography;
const { Option } = Select;

interface TwoFactorSetupProps {
  visible: boolean;
  onCancel: () => void;
  onSuccess: () => void;
  username: string;
  domain?: string;
}

type SetupMethod = 'totp' | 'yubikey_oath';

interface SetupFormData {
  method: SetupMethod;
  deviceName: string;
  slot?: number;
}

export const TwoFactorSetup: React.FC<TwoFactorSetupProps> = ({
  visible,
  onCancel,
  onSuccess,
  username,
  domain = ''
}) => {
  const [currentStep, setCurrentStep] = useState(0);
  const [form] = Form.useForm<SetupFormData>();
  const [setupResponse, setSetupResponse] = useState<TOTPSetupResponse | null>(null);
  const [verificationCode, setVerificationCode] = useState('');

  const setupMutation = useMutation({
    mutationFn: async (data: SetupFormData) => {
      if (data.method === 'totp') {
        return apiService.setupTOTP(username, domain, data.deviceName);
      } else {
        return apiService.setupYubiKeyOATH(username, domain, data.deviceName, data.slot || 1);
      }
    },
    onSuccess: (data) => {
      if (data.success) {
        setSetupResponse(data);
        setCurrentStep(1);
      } else {
        message.error(data.message || 'Setup failed');
      }
    },
    onError: (error: any) => {
      message.error(error.response?.data?.message || 'Setup failed');
    }
  });

  const verifyMutation = useMutation({
    mutationFn: async () => {
      if (!setupResponse) throw new Error('No setup response');
      // This would need to be implemented in your API service
      const response = await fetch('/api/v1/auth/user/verify-totp-setup', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({
          setup_token: setupResponse.setup_token,
          verification_code: verificationCode,
          method_id: setupResponse.method_id
        })
      });
      return response.json();
    },
    onSuccess: (data) => {
      if (data.success) {
        message.success('Two-factor authentication setup completed successfully!');
        onSuccess();
        handleCancel();
      } else {
        message.error(data.message || 'Verification failed');
      }
    },
    onError: () => {
      message.error('Verification failed');
    }
  });

  const handleCancel = () => {
    setCurrentStep(0);
    setSetupResponse(null);
    setVerificationCode('');
    form.resetFields();
    onCancel();
  };

  const handleMethodSetup = async () => {
    try {
      const values = await form.validateFields();
      setupMutation.mutate(values);
    } catch (error) {
      // Form validation failed
    }
  };

  const handleVerification = () => {
    if (!verificationCode || verificationCode.length !== 6) {
      message.error('Please enter a 6-digit verification code');
      return;
    }
    verifyMutation.mutate();
  };

  const selectedMethod = Form.useWatch('method', form);

  const renderMethodSelection = () => (
    <div style={{ padding: '24px 0' }}>
      <Title level={4} style={{ textAlign: 'center', marginBottom: '24px' }}>
        Choose Your Authentication Method
      </Title>
      
      <Form form={form} layout="vertical" initialValues={{ method: 'totp', slot: 1 }}>
        <Form.Item name="method" label="Authentication Method">
          <Radio.Group size="large" style={{ width: '100%' }}>
            <Space direction="vertical" style={{ width: '100%' }}>
              <Radio.Button 
                value="totp" 
                style={{ 
                  width: '100%', 
                  height: 'auto', 
                  padding: '16px',
                  textAlign: 'left',
                  display: 'flex',
                  alignItems: 'center'
                }}
              >
                <div style={{ display: 'flex', alignItems: 'center' }}>
                  <MobileOutlined style={{ fontSize: '24px', marginRight: '12px', color: '#1890ff' }} />
                  <div>
                    <div style={{ fontWeight: 'bold', fontSize: '16px' }}>Smartphone App (TOTP)</div>
                    <div style={{ fontSize: '14px', color: '#666' }}>
                      Use Google Authenticator, Authy, or other TOTP apps
                    </div>
                  </div>
                </div>
              </Radio.Button>
              
              <Radio.Button 
                value="yubikey_oath"
                style={{ 
                  width: '100%', 
                  height: 'auto', 
                  padding: '16px',
                  textAlign: 'left',
                  display: 'flex',
                  alignItems: 'center'
                }}
              >
                <div style={{ display: 'flex', alignItems: 'center' }}>
                  <KeyOutlined style={{ fontSize: '24px', marginRight: '12px', color: '#722ed1' }} />
                  <div>
                    <div style={{ fontWeight: 'bold', fontSize: '16px' }}>YubiKey OATH</div>
                    <div style={{ fontSize: '14px', color: '#666' }}>
                      Use your YubiKey hardware token for OATH-TOTP
                    </div>
                  </div>
                </div>
              </Radio.Button>
            </Space>
          </Radio.Group>
        </Form.Item>

        <Form.Item
          name="deviceName"
          label="Device Name"
          rules={[{ required: true, message: 'Please enter a device name' }]}
        >
          <Input 
            placeholder={selectedMethod === 'totp' ? "e.g., iPhone, Android Phone" : "e.g., YubiKey 5 NFC"}
            size="large"
          />
        </Form.Item>

        {selectedMethod === 'yubikey_oath' && (
          <Form.Item
            name="slot"
            label="YubiKey OATH Slot"
            rules={[{ required: true, message: 'Please select a slot' }]}
            extra="YubiKey supports multiple OATH slots. Choose an available slot for this account."
          >
            <Select size="large" placeholder="Select OATH slot">
              {Array.from({ length: 32 }, (_, i) => i + 1).map(slot => (
                <Option key={slot} value={slot}>
                  Slot {slot} {slot <= 2 ? '(Recommended)' : ''}
                </Option>
              ))}
            </Select>
          </Form.Item>
        )}
      </Form>

      <div style={{ marginTop: '24px', textAlign: 'center' }}>
        <Space>
          <Button onClick={handleCancel}>Cancel</Button>
          <Button 
            type="primary" 
            size="large" 
            onClick={handleMethodSetup}
            loading={setupMutation.isPending}
          >
            Continue Setup
          </Button>
        </Space>
      </div>
    </div>
  );

  const renderSetupInstructions = () => {
    if (!setupResponse) return null;

    const isYubiKey = form.getFieldValue('method') === 'yubikey_oath';

    return (
      <div style={{ padding: '24px 0' }}>
        <Title level={4} style={{ textAlign: 'center', marginBottom: '24px' }}>
          {isYubiKey ? 'Configure Your YubiKey' : 'Scan QR Code'}
        </Title>

        {isYubiKey ? (
          <Card>
            <div style={{ textAlign: 'center', marginBottom: '24px' }}>
              <SafetyCertificateOutlined style={{ fontSize: '48px', color: '#722ed1', marginBottom: '16px' }} />
              <Title level={4}>YubiKey OATH Setup</Title>
            </div>
            
            <Alert
              message="YubiKey Configuration Required"
              description={
                <div>
                  <p>To complete the setup, you need to configure your YubiKey using the YubiKey Manager or command line tools:</p>
                  <ol style={{ marginLeft: '20px' }}>
                    <li>Install YubiKey Manager from Yubico's website</li>
                    <li>Insert your YubiKey</li>
                    <li>Open YubiKey Manager and go to Applications → OATH</li>
                    <li>Click "Add Account" and enter the following details:</li>
                  </ol>
                </div>
              }
              type="info"
              showIcon
              style={{ marginBottom: '24px' }}
            />

            <Card size="small" style={{ backgroundColor: '#f6f6f6', marginBottom: '16px' }}>
              <div style={{ fontFamily: 'monospace' }}>
                <div><strong>Account Name:</strong> {username}{domain ? `@${domain}` : ''}</div>
                <div><strong>Issuer:</strong> Enterprise 2FA System (YubiKey)</div>
                <div><strong>Secret Key:</strong> {setupResponse.secret}</div>
                <div><strong>Slot:</strong> {form.getFieldValue('slot')}</div>
              </div>
            </Card>

            <Alert
              message="Manual Configuration"
              description="Copy the secret key above and manually enter it into your YubiKey using YubiKey Manager. Then test by generating a code and entering it below."
              type="warning"
              style={{ marginBottom: '24px' }}
            />
          </Card>
        ) : (
          <div style={{ textAlign: 'center' }}>
            <Card style={{ maxWidth: '300px', margin: '0 auto' }}>
              {setupResponse.qr_code_image && (
                <QRCode 
                  value={setupResponse.qr_code_uri || ''} 
                  size={240}
                  style={{ marginBottom: '16px' }}
                />
              )}
              <Paragraph>
                Scan this QR code with your authenticator app (Google Authenticator, Authy, etc.)
              </Paragraph>
            </Card>

            <Divider>OR</Divider>

            <Card size="small" style={{ backgroundColor: '#f6f6f6' }}>
              <Text strong>Manual Entry:</Text>
              <br />
              <Text copyable code style={{ fontSize: '12px' }}>
                {setupResponse.secret}
              </Text>
            </Card>
          </div>
        )}

        <div style={{ marginTop: '32px' }}>
          <Title level={5}>Verify Setup</Title>
          <Text>Enter the 6-digit code from your {isYubiKey ? 'YubiKey' : 'authenticator app'}:</Text>
          <div style={{ marginTop: '16px', maxWidth: '200px', margin: '16px auto 0' }}>
            <Input
              value={verificationCode}
              onChange={(e) => setVerificationCode(e.target.value)}
              placeholder="000000"
              size="large"
              maxLength={6}
              style={{ fontSize: '24px', textAlign: 'center', letterSpacing: '4px' }}
            />
          </div>
          
          <div style={{ marginTop: '24px', textAlign: 'center' }}>
            <Space>
              <Button onClick={() => setCurrentStep(0)}>Back</Button>
              <Button 
                type="primary" 
                size="large"
                onClick={handleVerification}
                loading={verifyMutation.isPending}
                disabled={verificationCode.length !== 6}
              >
                Verify & Complete
              </Button>
            </Space>
          </div>
        </div>
      </div>
    );
  };

  const steps = [
    {
      title: 'Choose Method',
      description: 'Select authentication method',
      icon: <SecurityScanOutlined />
    },
    {
      title: 'Setup & Verify',
      description: 'Configure and verify your method',
      icon: <QrcodeOutlined />
    }
  ];

  return (
    <Modal
      title="Two-Factor Authentication Setup"
      open={visible}
      onCancel={handleCancel}
      footer={null}
      width={600}
      centered
      destroyOnClose
    >
      <Steps current={currentStep} items={steps} style={{ marginBottom: '32px' }} />
      
      <Spin spinning={setupMutation.isPending || verifyMutation.isPending}>
        {currentStep === 0 && renderMethodSelection()}
        {currentStep === 1 && renderSetupInstructions()}
      </Spin>
    </Modal>
  );
};