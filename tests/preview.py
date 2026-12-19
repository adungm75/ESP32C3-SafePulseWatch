from PIL import Image,ImageDraw,ImageFont
from pathlib import Path
import os
os.chdir(Path(__file__).resolve().parents[1]/'docs/oled')
sheet=Image.new('RGB',(1320,940),'#0b1724')
d=ImageDraw.Draw(sheet)
font=ImageFont.truetype('DejaVuSans.ttf',18)
for i,name in enumerate('home health activity fall alert link setup border check inverse'.split()):
 data=Path(name+'.bin').read_bytes()
 assert len(data)==1024
 im=Image.new('RGB',(128,64),'#010608')
 for y in range(64):
  for x in range(128):
   if data[y//8*128+x]&(1<<(y%8)):im.putpixel((x,y),(104,227,250))
 im.save(name+'-native.png')
 im.resize((768,384),Image.Resampling.NEAREST).save(name+'.png')
 if i<9:
  x=24+(i%3)*435;y=44+(i//3)*284
  d.text((x,y-18),['01    Đồng hồ','02    Sức khỏe','03    Hoạt động','04    Đếm ngược','05    Cảnh báo','06    Kết nối','07    Cấu hình','08    Biên và bốn góc','09    Mẫu xen kẽ'][i],font=font,fill='#b8cfdf')
  d.rounded_rectangle((x-6,y+18,x+390,y+222),12,fill='#28394b')
  sheet.paste(im.resize((384,192),Image.Resampling.NEAREST),(x,y+24))
d.text((24,874),'SafePulse C3    /    SSD1306    •    128 × 64 px    /    Framebuffer 1 bit',font=font,fill='#65dfe9')
sheet.save('Preview.png')
