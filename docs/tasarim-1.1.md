# Ses Masası 1.1 tasarımı

**Amaç:** İki ya da daha çok kulaklığı, Voicemeeter açmadan, tam denetimle ve aynı anda çalar halde kullanmak.

**Değişmeyenler:** sarı siyah görünüm, tek exe, kurulum ve sürücü yok, internet yok.
**Bu sürümde yok:** uygulama başına kanal (oyun, Discord, müzik).

## Değerlendirilen yollar
| Yol | Artısı | Eksisi |
|---|---|---|
| **Kurulu sanal aygıtı kullan (seçilen)** | Ek sürücü yok, A1 de mikserden geçer | Bilgisayarda VB-CABLE ya da Voicemeeter olmalı |
| Kendi sanal sürücümüzü yaz | Hiçbir şeye bağlı değil | Microsoft imzası gerekir, ücretli ve uzun |
| Olduğu gibi bırak, elle anlat | İş yok | Kullanıcı ana çıkışı her seferinde elle değiştirir |

## Davranış
1. **Tam denetim:** Tek tık. Windows ana çıkışı sanal aygıta geçer, eski ana çıkış bir A çıkışında kalır.
   - Eski ana çıkış, değişiklikten ÖNCE diske yazılır. Çıkışta, motor kapanınca ve oturum kapanınca geri alınır. Çökerse sonraki açılış geri alır.
   - Açılınca duyulmaz bir deneme sesiyle sanal aygıtın ses geçirdiği sınanır. Geçirmiyorsa kendiliğinden geri döner.
   - Kullanıcı Windows'ta ana çıkışı elle değiştirirse onun seçimi kalır, tam denetim kapanır.
   - Voicemeeter açıksa onun aygıtı kullanılmaz (ses iki kez çalar).
   - Windows ses tuşları çalışmaya devam eder.
2. **Eşitle:** İki kulaklığa aynı anda "tık" gider. Tek kaydırıcı, hangisi erkense onu geciktirir. Sırayla bütün çıkışlar gezilir. Gecikme, kulaklık başına hatırlanır.
3. **Gecikme düzeltmesi:** Takılmadan sonra eklenen pay, ses bir süre temiz kalınca yavaşça iner. İndikten sonra yine takılırsa bir sonraki iniş için daha uzun beklenir.
4. **Sahneler:** Düğme, fader ve yolları adla saklar. Cihaz ve gecikme sahneye girmez. Oyun, Yayın ve Gece hazır gelir.
