Rails.application.routes.draw do
  scope ActiveStorage.routes_prefix do
    post  "/tus"          => "active_storage/tus_uploads#create", as: :rails_tus_uploads
    match "/tus/:token"   => "active_storage/tus_uploads#update", as: :rails_tus_upload, via: %i[ get patch delete ]
    match "/tus(/:token)" => "active_storage/tus_uploads#update", via: :options
  end
end
