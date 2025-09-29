import React, { useState } from 'react';
import {
  Card,
  Button,
  Space,
  Alert,
  Typography,
  Input,
  Select,
  message
} from 'antd';
import {
  DeleteOutlined,
  ExperimentOutlined
} from '@ant-design/icons';
import { useMutation } from '@tanstack/react-query';
import apiService from '../services/api';

const { Text } = Typography;
const { Option } = Select;

export const QuickTest2FA: React.FC = () => {
  const [testUserId, setTestUserId] = useState('');

  const deleteMutation = useMutation({
    mutationFn: ({ userId, methodId }: { userId: string; methodId: string }) =>
      apiService.deleteUser2FAMethod(userId, methodId),
    onSuccess: () => {
      message.success('2FA method deleted - user can now set up new 2FA methods');
    },
    onError: () => {
      message.error('Failed to delete 2FA method');
    },
  });

  const getMethods = async (userId: string) => {
    try {
      const response = await apiService.getUser2FAMethods(userId);
      const methods = response.methods || [];
      
      if (methods.length === 0) {
        message.info('No 2FA methods found for this user');
        return;
      }

      // Delete all methods to reset the user for testing
      for (const method of methods) {
        await deleteMutation.mutateAsync({ userId, methodId: method.id });
      }
      
      message.success(`Deleted ${methods.length} 2FA method(s). User can now test YubiKey OATH setup!`);
    } catch (error) {
      message.error('Failed to fetch/delete 2FA methods');
    }
  };

  return (
    <Card
      title={
        <Space>
          <ExperimentOutlined />
          <span>Quick 2FA Testing</span>
        </Space>
      }
      style={{ marginBottom: '24px' }}
    >
      <Alert
        message="Reset User 2FA for Testing"
        description="Use this to delete all 2FA methods from a user so you can test the YubiKey OATH setup dialog in the credential provider."
        type="info"
        style={{ marginBottom: '16px' }}
        showIcon
      />

      <Space direction="vertical" style={{ width: '100%' }}>
        <Text strong>Select Test User:</Text>
        
        <Select
          placeholder="Choose a test user ID"
          style={{ width: '300px' }}
          value={testUserId}
          onChange={setTestUserId}
          showSearch
          optionFilterProp="children"
        >
          <Option value="01234567-89ab-cdef-0123-456789abcdef">Test User 1</Option>
          <Option value="11111111-2222-3333-4444-555555555555">Test User 2</Option>
          <Option value="aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee">Test User 3</Option>
        </Select>

        <Text type="secondary" style={{ fontSize: '12px' }}>
          Or enter a custom user ID:
        </Text>
        
        <Input
          placeholder="Enter user UUID"
          value={testUserId}
          onChange={(e) => setTestUserId(e.target.value)}
          style={{ width: '300px' }}
        />

        <Button
          type="primary"
          icon={<DeleteOutlined />}
          onClick={() => getMethods(testUserId)}
          disabled={!testUserId}
          loading={deleteMutation.isPending}
          danger
        >
          Reset User's 2FA Methods
        </Button>
      </Space>

      <Alert
        message="Testing Instructions"
        description={
          <div>
            <p><strong>1.</strong> Use this tool to reset a user's 2FA methods</p>
            <p><strong>2.</strong> Go to the Windows credential provider</p>
            <p><strong>3.</strong> Try logging in with the user</p>
            <p><strong>4.</strong> The credential provider will show the 2FA setup dialog</p>
            <p><strong>5.</strong> Click "HOTP Setup" to test the new YubiKey OATH flow!</p>
          </div>
        }
        type="success"
        style={{ marginTop: '16px' }}
      />
    </Card>
  );
};