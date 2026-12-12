# Resumable uploads: the libtus gem (libtus/), with its Active Storage integration.
Rails.application.config.to_prepare do
  ActiveStorage::Tus.max_size = Koppu::MAX_BYTE_SIZE

  # How long someone has to come back and finish an upload. Abandoned ones are staged bytes
  # nobody will ever download, so this is shorter than a shared file's own life
  # (Rails.configuration.FILE_EXPIRY_DAYS). Swept up by ActiveStorage::Tus.purge_expired,
  # scheduled in config/recurring.yml.
  ActiveStorage::Tus.expire_in = 1.day
end
