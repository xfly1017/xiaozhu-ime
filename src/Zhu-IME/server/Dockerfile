FROM python:3.11-slim
WORKDIR /app
COPY requirements.txt ./
RUN pip install --no-cache-dir -r requirements.txt
COPY ime_sync.py sms_tencent.py ./
USER 65532:65532
ENV IME_SYNC_HOST=0.0.0.0
CMD ["python", "ime_sync.py"]
