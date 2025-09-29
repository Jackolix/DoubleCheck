import React, { useState } from 'react'
import { Button, Card, Form, Input, Typography, Alert, Space } from 'antd'
import { UserOutlined, MailOutlined, LockOutlined, CheckCircleOutlined } from '@ant-design/icons'
import apiService from '../services/api'

const { Title, Text, Paragraph } = Typography

interface SetupFormData {
  username: string
  email: string
  password: string
  confirmPassword: string
}

export const SetupWizard: React.FC = () => {
  const [form] = Form.useForm()
  const [loading, setLoading] = useState(false)
  const [error, setError] = useState<string | null>(null)
  const [setupComplete, setSetupComplete] = useState(false)

  const handleSubmit = async (values: SetupFormData) => {
    if (values.password !== values.confirmPassword) {
      setError('Passwords do not match')
      return
    }

    setLoading(true)
    setError(null)

    try {
      const data = await apiService.initializeSetup({
        username: values.username,
        email: values.email,
        password: values.password,
      })

      console.log('Setup completed successfully:', data)
      setSetupComplete(true)
      
      // Refresh the page after a short delay to re-check setup status
      setTimeout(() => {
        window.location.reload()
      }, 2000)
    } catch (err) {
      console.error('Setup error:', err)
      setError(err instanceof Error ? err.message : 'An unknown error occurred')
    } finally {
      setLoading(false)
    }
  }

  if (setupComplete) {
    return (
      <div style={{ 
        minHeight: '100vh', 
        display: 'flex', 
        alignItems: 'center', 
        justifyContent: 'center',
        background: 'linear-gradient(135deg, #667eea 0%, #764ba2 100%)'
      }}>
        <Card style={{ maxWidth: 500, width: '100%', textAlign: 'center' }}>
          <Space direction="vertical" size="large" style={{ width: '100%' }}>
            <CheckCircleOutlined style={{ fontSize: 64, color: '#52c41a' }} />
            <Title level={2}>Setup Complete!</Title>
            <Paragraph>
              Your Enterprise 2FA system has been successfully configured. 
              The page will refresh shortly to complete the setup.
            </Paragraph>
          </Space>
        </Card>
      </div>
    )
  }

  return (
    <div style={{ 
      minHeight: '100vh', 
      display: 'flex', 
      alignItems: 'center', 
      justifyContent: 'center',
      background: 'linear-gradient(135deg, #667eea 0%, #764ba2 100%)',
      padding: '20px'
    }}>
      <Card style={{ maxWidth: 500, width: '100%' }}>
        <Space direction="vertical" size="large" style={{ width: '100%', textAlign: 'center' }}>
          <div>
            <Title level={2} style={{ color: '#1890ff', margin: 0 }}>
              Welcome to Enterprise 2FA
            </Title>
            <Text type="secondary">
              Let's get your system set up
            </Text>
          </div>

          <div style={{ textAlign: 'left', width: '100%' }}>
            <Title level={4}>Create Administrator Account</Title>
            <Paragraph type="secondary">
              You'll need to create an administrator account to manage your 2FA system. 
              This account will have full access to user management, machine registration, and system settings.
            </Paragraph>
          </div>

          {error && (
            <Alert
              message="Setup Error"
              description={error}
              type="error"
              showIcon
              closable
              onClose={() => setError(null)}
            />
          )}

          <Form
            form={form}
            onFinish={handleSubmit}
            layout="vertical"
            style={{ width: '100%' }}
          >
            <Form.Item
              name="username"
              label="Username"
              rules={[
                { required: true, message: 'Please enter a username' },
                { min: 3, message: 'Username must be at least 3 characters' }
              ]}
            >
              <Input 
                prefix={<UserOutlined />} 
                placeholder="Enter admin username"
                size="large"
              />
            </Form.Item>

            <Form.Item
              name="email"
              label="Email"
              rules={[
                { required: true, message: 'Please enter an email address' },
                { type: 'email', message: 'Please enter a valid email address' }
              ]}
            >
              <Input 
                prefix={<MailOutlined />} 
                placeholder="Enter admin email"
                size="large"
                type="email"
              />
            </Form.Item>

            <Form.Item
              name="password"
              label="Password"
              rules={[
                { required: true, message: 'Please enter a password' },
                { min: 8, message: 'Password must be at least 8 characters' }
              ]}
            >
              <Input.Password 
                prefix={<LockOutlined />} 
                placeholder="Enter password"
                size="large"
              />
            </Form.Item>

            <Form.Item
              name="confirmPassword"
              label="Confirm Password"
              rules={[
                { required: true, message: 'Please confirm your password' }
              ]}
            >
              <Input.Password 
                prefix={<LockOutlined />} 
                placeholder="Confirm password"
                size="large"
              />
            </Form.Item>

            <Form.Item style={{ marginBottom: 0 }}>
              <Button
                type="primary"
                htmlType="submit"
                loading={loading}
                size="large"
                block
                style={{ marginTop: '16px' }}
              >
                Complete Setup
              </Button>
            </Form.Item>
          </Form>

          <div style={{ textAlign: 'center', marginTop: '20px' }}>
            <Text type="secondary" style={{ fontSize: '12px' }}>
              By completing setup, you agree that this admin account will have full system access
            </Text>
          </div>
        </Space>
      </Card>
    </div>
  )
}