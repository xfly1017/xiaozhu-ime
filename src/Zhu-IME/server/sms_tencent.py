"""Tencent SMS adapter. Credentials and approved template stay on the server."""

import os


class TencentSmsSender:
    def __init__(self, secret_id, secret_key, app_id, sign_name, template_id):
        self.secret_id = secret_id
        self.secret_key = secret_key
        self.app_id = app_id
        self.sign_name = sign_name
        self.template_id = template_id

    @classmethod
    def from_environment(cls):
        names = (
            "TENCENT_SECRET_ID", "TENCENT_SECRET_KEY", "IME_SMS_SDK_APP_ID",
            "IME_SMS_SIGN_NAME", "IME_SMS_TEMPLATE_ID",
        )
        values = [os.environ.get(name, "") for name in names]
        if not all(values):
            raise RuntimeError("IME SMS configuration is incomplete")
        return cls(*values)

    def __call__(self, phone: str, code: str) -> None:
        from tencentcloud.common import credential
        from tencentcloud.sms.v20210111 import models, sms_client

        client = sms_client.SmsClient(
            credential.Credential(self.secret_id, self.secret_key), "ap-guangzhou"
        )
        request = models.SendSmsRequest()
        request.SmsSdkAppId = self.app_id
        request.SignName = self.sign_name
        request.TemplateId = self.template_id
        request.TemplateParamSet = [code]
        request.PhoneNumberSet = [phone]
        response = client.SendSms(request)
        if not response.SendStatusSet or response.SendStatusSet[0].Code != "Ok":
            raise RuntimeError("SMS provider rejected request")
