/**
 * @file
 */

#include "HTTPMetricSender.h"
#include "core/Log.h"
#include "http/Http.h"
#include "io/Stream.h"

namespace metric {

HTTPMetricSender::HTTPMetricSender(const core::String &url, const core::String &userAgent) : _request(url, http::RequestType::POST) {
	_request.addHeader("Content-Type", "application/json");
#ifdef __EMSCRIPTEN__
	// Browsers supply their own User-Agent.
	_request.addHeader("X-Vengi-User-Agent", userAgent);
#else
	_request.setUserAgent(userAgent);
#endif
}

bool HTTPMetricSender::send(const char *buffer) const {
	http::Request request = _request;
	if (!request.setBody(buffer)) {
		return false;
	}
	return _client.execute(request) != 0;
}

bool HTTPMetricSender::init() {
	_request.noCache();
	return true;
}

void HTTPMetricSender::shutdown() {
	_client.cancelAll();
}

} // namespace metric
