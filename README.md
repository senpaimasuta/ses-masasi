# Ses Masası

Windows için Türkçe, ücretsiz ve açık kaynaklı ses mikseri. Bilgisayarın sesini aynı anda birden fazla kulaklığa verir, mikrofonu ve ek bir girişi karıştırır, istersen kaydeder.

![Ses Masası](docs/ekran.png)

[English](#english)

## Neler yapar

- **3 giriş:** mikrofon, ek giriş (yakalama kartı, ikinci mikrofon) ve bilgisayar sesi
- **4 çıkış (A1-A4):** kablolu, USB, Bluetooth ya da HDMI, hepsi aynı anda
- **Yönlendirme:** her girişin hangi çıkışlara gideceğini tek tıkla seçersin
- **Giriş başına:** 3 bantlı EQ, gürültü kapısı, kompresör, denge, mono, solo, susturma
- **Çıkış başına:** bas, tiz, 500 ms'ye kadar geciktirme, mono, susturma
- **Kıs:** mikrofonda konuşurken bilgisayar sesini kendiliğinden kısar
- **Kayıt:** seçtiğin kanalları 24 bit WAV olarak `Müzik\Ses Masası` klasörüne yazar
- Her çıkışta sınırlayıcı: ses patlamaz
- Kulaklık çıkıp takılınca kendini toparlar, tepside çalışır, Windows ile başlayabilir

Kurulum, sürücü ve internet bağlantısı gerektirmez. Tek dosyadır.

## Başlangıç

1. Sürümler (Releases) sayfasından `SesMasasi.exe` dosyasını indir ve aç. Program imzasız olduğu için Windows ilk açılışta uyarabilir: **Ek bilgi > Yine de çalıştır**.
2. **A1** Windows'un ana çıkışıdır ve hazır gelir. **A2**, **A3** ve **A4** altından diğer kulaklıkları seç. Bilgisayar sesi hemen hepsine gider.
3. Mikrofon kullanacaksan **Mikrofon** kanalından cihazını seç ve gideceği çıkışları yak.

Bir düğmenin üstüne gelince ne işe yaradığı altta yazar. Çift tık sıfırlar, Shift ince ayar yapar, fare tekeri de çalışır.

## Tam denetim

Ana çıkıştaki sesi Windows kendisi çalar. Bu yüzden mikser o çıkışa EQ ya da gecikme uygulayamaz ve mikrofonu oraya ekleyemez. Diğer çıkışlar da ana çıkıştan yaklaşık 60 ms sonra çalar.

Bütün çıkışlar mikserden geçsin istersen:

1. Ücretsiz [VB-CABLE](https://vb-audio.com/Cable/) sanal kablosunu kur ve bilgisayarı yeniden başlat.
2. Windows ses ayarlarında ana çıkışı **CABLE Input** yap.
3. Ses Masası'nda A1'e kendi kulaklığını seç.

### Discord ya da OBS'e karışık ses göndermek

Boştaki bir çıkışa sanal kablo seç (ana çıkış olarak kullandığından farklı bir kablo olmalı), istediğin kanalları oraya yönlendir. Discord ya da OBS'te mikrofon olarak o kablonun **Output** ucunu seç.

## Sık karşılaşılanlar

| Durum | Çözüm |
|---|---|
| Bluetooth kulaklık geriden geliyor | Diğer çıkışların **Geciktir** düğmesini aç |
| Bluetooth kulaklığın sesi boğuk | Onun mikrofonunu kullanma, ayrı bir mikrofon seç |
| "Başka program kullanıyor" | O cihazı tek başına kullanan programı kapat |
| "Mikrofon izni kapalı" | Windows Ayarları > Gizlilik > Mikrofon, masaüstü uygulamalarına izin ver |
| Uygulamanın sesi gelmiyor | Uygulama Windows'un ana çıkışını kullanmalı |

## Derleme

```sh
sudo apt install g++-mingw-w64-x86-64   # Windows'ta MSYS2 / MinGW-w64
./derle.sh                              # build/SesMasasi.exe
g++ -O2 -std=c++17 -Isrc testler/test_mixer.cpp -o test && ./test
```

| Dosya | Görev |
|---|---|
| `src/resampler.h` | Cihazlar arası saat farkını düzelten örnekleme hızı çevirici |
| `src/effects.h` | EQ, gürültü kapısı, kompresör, sınırlayıcı |
| `src/mixer.h` | Yönlendirme ve karıştırma |
| `src/engine.h` | WASAPI yakalama, çalma ve kayıt |
| `src/app.h`, `src/main.cpp` | Ayarlar ve arayüz |

Windows 10 (1809) ve sonrası, 64 bit.

## English

Ses Masası ("sound desk") is a free, open-source audio mixer for Windows with a Turkish interface. It plays PC audio on up to four headphones or speakers at once, mixes in a microphone and one extra input, and records to 24-bit WAV. Each input has a 3-band EQ, noise gate, compressor and per-output routing; each output has tone controls, delay and a limiter. It is a single portable file and needs no driver. For full control over the main output, pair it with a virtual cable such as VB-CABLE.

## Lisans

[MIT](LICENSE). VB-CABLE, VB-Audio'nun ürünüdür ve bu projeye dahil değildir.
