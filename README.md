# Drop Share README

## Thanks to:

*File icons:*
https://www.untitledui.com/resources/file-icons
https://www.figma.com/community/file/1113398399853613530/40-file-type-file-extension-icon
https://github.com/dmhendricks/file-icon-vectors

*File upload protocol* 
https://tus.io/protocols/resumable-upload

https://oneuptime.com/blog/post/2026-01-27-rails-activestorage-file-uploads/view
https://youtu.be/wFUy120Fts8
https://avohq.io/blog/rails-s3-direct-uploads
How QR works : https://www.youtube.com/watch?v=w5ebcowAJD8

### Application

![Application Preview](public/readme/drop.png)

![Application Design Structure](public/readme/skeleton.png)

* Ruby version
ruby -v 4.0.1
rails -v 8.1.3

* System dependencies
  libvips v8.6+
  ffmpeg v3.4+
  poppler

* Deployment instructions
```bash
./deploy.sh   # copies this folder to the server, builds the app there and restarts it
```

<details>
<summary>First-time server setup</summary>

**1. On the server:** install packages

```bash
sudo fallocate -l 2G /swapfile2 && sudo chmod 600 /swapfile2 && sudo mkswap /swapfile2 && sudo swapon /swapfile2
sudo apt update
sudo apt install -y build-essential git pkg-config swig libyaml-dev libssl-dev zlib1g-dev libffi-dev \
  libreadline-dev libvips42t64 ffmpeg poppler-utils libjemalloc2 nginx certbot python3-certbot-nginx
sudo mkdir -p /srv/dropshare && sudo chown ubuntu:ubuntu /srv/dropshare
```

**2. On your computer:** copy the code and master key

```bash
./deploy.sh copy
scp -p -i ssh/ssh-key-2026-04-14.key config/master.key ubuntu@141.148.209.128:/srv/dropshare/config/
```

**3. On the server:** install Ruby, the service, Nginx, and open ports 80 and 443

```bash
cd /srv/dropshare
curl https://mise.run | sh
~/.local/bin/mise use -g ruby@$(sed 's/ruby-//' .ruby-version)   # run again when .ruby-version changes

sudo cp deploy/dropshare.service /etc/systemd/system/
sudo systemctl enable dropshare

sudo cp deploy/nginx.conf /etc/nginx/sites-enabled/dropshare
sudo rm /etc/nginx/sites-enabled/default
sudo sed -i 's/^user www-data;/user ubuntu;/' /etc/nginx/nginx.conf

RULE='INPUT -p tcp -m state --state NEW -m multiport --dports 80,443 -j ACCEPT'
sudo sed -i "/^-A INPUT -j REJECT/i -A $RULE" /etc/iptables/rules.v4
sudo iptables -I $RULE
```

**4. On your computer:** run `./deploy.sh`. It must end with "Deployed". Visitors still see the old site.

**5. On the server:** switch from the old Docker site (downtime starts)

```bash
sudo systemctl stop dropshare
docker stop kamal-proxy drop_share-web-b932019d225b0558fa1246400f55a8462ee2d847
sudo rsync -a --delete --chown=ubuntu:ubuntu /var/lib/docker/volumes/drop_share_storage/_data/ /srv/dropshare/storage/
sudo systemctl restart nginx
sudo certbot --nginx --redirect -d dropshare.akilesh.in
```

**6. On your computer:** run `./deploy.sh` again. The new site is live.

To go back to the old site:

```bash
sudo systemctl disable --now nginx dropshare
docker start kamal-proxy drop_share-web-b932019d225b0558fa1246400f55a8462ee2d847
```

</details>

* Primary colour
#000F89 - https://en.wikipedia.org/wiki/Copper_phthalocyanine
#0E1012 - https://akilesh.in

## CSS

Design system insp: https://hds.hel.fi/

base/ → global rules
layout/ → structure (grid, flex, drawer)
components/ → reusable UI pieces
pages/ → page-specific tweaks

Naming convention class-based styling 
 #00008B
## Javascript
*SSR in Rails*
```js

```

## DB Structure
folders - koppuraikal - கோப்புறைகள்
files - koppukal - கோப்புகள்
stats

bin/rails generate model Koppurai koppu:attachment

## Helper commands
```ruby
Rails.logger.info ("DEBUG :::: #{file_size}")
```


Edit or update creadentials (master key requed)
```bash
rails credentials:edit
```
**View Jobs**
https://github.com/rails/mission_control-jobs

### Delete all records and asserts (depricated)

**In production**
```ruby
ActiveStorage::Attachment.all.each { |attachment| attachment.purge }

# remove orphan file records
Koppu.left_joins(:koppu_attachment)
      .where(active_storage_attachments: { id: nil })
      .destroy_all

# remove empty folders
Koppurai.left_joins(:koppus)
         .where(koppus: { id: nil })
         .destroy_all
```
**In Dev**
```ruby
ActiveStorage::Attachment.delete_all
ActiveStorage::Blob.delete_all

Koppu.delete_all
Koppurai.delete_all
```

#### TODO: 
[x] Text file read/preview in browser
* remove unattached files - https://guides.rubyonrails.org/active_storage_overview.html#purging-unattached-uploads
* Serve Large files directly - https://writesoftwarewell.com/serving-large-files-rails-nginx-thruster
* Optimise rails Sqlite - https://fractaledmind.com/2024/04/15/sqlite-on-rails-the-how-and-why-of-optimal-performance/
* use import map - https://videojs.org/
* Paste files to upload
* Toaster and file progress
* Direct upload & large file upload
* Firefox multiple files copy paste with kyebinding not workin


#### Stress Test:

<img width="1911" height="1032" alt="image" src="https://github.com/user-attachments/assets/630e0cd8-902d-4b06-97dd-9783ad998b7c" />
74 file , 900mb
