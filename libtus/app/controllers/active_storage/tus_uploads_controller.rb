# The tus endpoint, beside Active Storage's direct uploads. Everything is answered by
# ActiveStorage::Tus -- that is, by libtus.
#
#   POST    /rails/active_storage/tus          create an upload, told how many bytes to expect
#   HEAD    /rails/active_storage/tus/:token   how many of them are held
#   PATCH   /rails/active_storage/tus/:token   send the next ones, from a given offset
#   DELETE  /rails/active_storage/tus/:token   throw the upload away
#   OPTIONS /rails/active_storage/tus          what the server supports
class ActiveStorage::TusUploadsController < ActiveStorage::BaseController
  # Creating an upload is a form request like any other, so it keeps CSRF protection. The
  # requests that follow are addressed by an unguessable upload token, which is what
  # authorizes them.
  skip_forgery_protection except: :create

  def create
    respond
  end

  def update
    respond
  end

  private
    def respond
      status, headers = ActiveStorage::Tus.call(request, token: params[:token])

      response.headers.merge!(headers)
      head status
    end
end
