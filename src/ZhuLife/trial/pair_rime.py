"""Display an ephemeral local pairing code without writing it to disk."""
import base64
from pathlib import Path
import sys
import threading
import time
import tkinter as tk
from PIL import ImageTk
import qrcode

sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'FocusInput-Windows/scripts'))
import focus_sync as owner


def main():
    if not owner.KNOWLEDGE_KEY.exists():
        raise RuntimeError('Windows pairing unavailable')
    _,info=owner.request('POST','/ime/sync/v1/pairings',owner.refreshed_token())
    pair_id=info['pairId']
    key=base64.urlsafe_b64encode(owner.knowledge_key()).rstrip(b'=').decode('ascii')
    url=owner.config()['server'].rstrip('/')+'/ime/sync/pair/'+pair_id+'#'+info['claimSecret']+'.'+key
    root=tk.Tk()
    root.title('小住输入法 · 个人词库配对')
    root.configure(bg='white')
    tk.Label(root,text='用华为手机打开小住九键测试版 → 个人词库同步 → 扫码配对',
             bg='white',pady=12,font=('Microsoft YaHei UI',12)).pack()
    qr=qrcode.QRCode(box_size=6,border=4)
    qr.add_data(url)
    photo=ImageTk.PhotoImage(qr.make_image().convert('RGB'))
    image=tk.Label(root,image=photo,bg='white')
    image.pack()
    status=tk.Label(root,bg='white',pady=12)
    status.pack()
    deadline=time.monotonic()+min(info['expiresIn'],300)
    done=threading.Event()
    def poll():
        while time.monotonic()<deadline:
            try:
                code,reply=owner.request('GET','/ime/sync/v1/pairings/'+pair_id,
                    headers={'X-Ime-Pair-Secret':info['pollSecret']})
                if code==200 and reply.get('status')=='claimed':
                    owner.write_atomic(owner.ROOT/'rime-sync-enabled',b'1')
                    done.set()
                    return
            except OSError:
                pass
            time.sleep(3)
    def update():
        left=int(deadline-time.monotonic())
        if done.is_set() or left<=0:
            image.destroy()
            status.configure(text='配对已确认' if done.is_set() else '二维码已过期')
            root.after(3000,root.destroy)
        else:
            status.configure(text=f'请勿转发 · {left} 秒后过期')
            root.after(500,update)
    threading.Thread(target=poll,daemon=True).start()
    update()
    root.mainloop()
    print('Paired' if done.is_set() else 'Not confirmed')


if __name__=='__main__':
    main()
