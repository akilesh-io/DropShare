module ActiveStorage
  module Tus
    # Adds /rails/active_storage/tus (or wherever config.active_storage.routes_prefix puts
    # Active Storage's routes) to the app, and stages uploads under storage/tus by default.
    class Engine < ::Rails::Engine
      initializer "libtus.storage_path" do |app|
        ActiveStorage::Tus.storage_path ||= app.root.join(Rails.env.test? ? "tmp/storage/tus" : "storage/tus")
      end
    end
  end
end
