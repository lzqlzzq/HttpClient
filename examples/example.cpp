#include "httpclient/HttpClient.hpp"
#include "httpclient/RetryStrategies.hpp"

#include <chrono>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

void printResponse(const http_client::HttpResponse& response) {
	std::cout << "Elapsed: " << response.transferInfo.total << "s" << std::endl;
	std::cout << "Status: " << response.status << std::endl;
	std::cout << "Headers:" << std::endl;
	for (const auto& h : response.headers) {
		std::cout << "  " << h << std::endl;
	}
	std::cout << "Body: " << std::endl << response.body << std::endl;
}

void testGET() {
	std::cout << "GET request..." << std::endl;

	http_client::HttpRequest request;
	request.url = "https://httpbin.org/get";
	request.methodName = "GET";

	http_client::HttpTransfer transfer(request);
	transfer.perform_blocking();

	printResponse(transfer.getResponse());
}

void testPOST() {
	std::cout << "POST request..." << std::endl;

	std::string jsonBody = R"({"name":"test","value":"123"})";

	http_client::HttpRequest request;
	request.url = "https://httpbin.org/post";
	request.methodName = "POST";
	request.headers = {"Content-Type: application/json"};
	request.body = jsonBody;

	http_client::HttpTransfer transfer(request);
	transfer.perform_blocking();

	printResponse(transfer.getResponse());
}

// Global mutex for protecting cout in multi-threaded tests
std::mutex cout_mutex;

void testAsyncConcurrent() {
	std::cout << "\n========================================" << std::endl;
	std::cout << "Async Concurrent GET Requests..." << std::endl;
	std::cout << "========================================" << std::endl;

	const int numRequests = 5;

	auto& client = http_client::HttpClient::getDefault();

	std::cout << "\nLaunching " << numRequests << " concurrent GET requests..." << std::endl;

	auto startTime = std::chrono::high_resolution_clock::now();

	std::vector<std::thread> threads;
	std::vector<http_client::HttpResponse> responses(numRequests);

	for (int i = 0; i < numRequests; ++i) {
		threads.emplace_back([&client, &responses, i]() {
			try {
				{
					std::lock_guard<std::mutex> lock(cout_mutex);
					std::cout << "\n[Thread " << i << "] Sending request." << std::endl;
				}

				http_client::HttpRequest request;
				request.url = "https://httpbin.org/get?thread=" + std::to_string(i);
				request.methodName = "GET";

				responses[i] = client.request(request);

				{
					std::lock_guard<std::mutex> lock(cout_mutex);
					std::cout << "[Thread " << i << "] Response received:" << std::endl;
					std::cout << "  Status: " << responses[i].status << std::endl;
					std::cout << "  Elapsed: " << responses[i].transferInfo.total << "s" << std::endl;
					std::cout << "  Body length: " << responses[i].body.length() << std::endl;
					std::cout << "  Body:" << std::endl << responses[i].body << std::endl;
					std::cout << std::endl;
				}
			} catch (const std::exception& e) {
				std::lock_guard<std::mutex> lock(cout_mutex);
				std::cerr << "[Thread " << i << "] Exception: " << e.what() << std::endl;
			}
		});
	}

	for (auto& thread : threads) {
		thread.join();
	}

	auto endTime = std::chrono::high_resolution_clock::now();
	auto totalDuration = std::chrono::duration_cast<std::chrono::milliseconds>(endTime - startTime);

	std::cout << "\n----------------------------------------" << std::endl;
	std::cout << "Results Summary:" << std::endl;
	std::cout << "----------------------------------------" << std::endl;
	std::cout << "Total requests: " << numRequests << std::endl;
	std::cout << "Total wall-clock time: " << totalDuration.count() / 1000.0 << "s" << std::endl;
	std::cout << "----------------------------------------" << std::endl;
}

void testCancel() {
	auto& client = http_client::HttpClient::getDefault();

	std::cout << "Cancel request through connection pool..." << std::endl;

	http_client::HttpRequest request;
	request.url = "https://httpbin.org/delay/10";
	request.methodName = "GET";

	auto transferState = client.send_request(request);

	auto now1 = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
	std::cout << "[" << std::put_time(std::localtime(&now1), "%Y-%m-%d %H:%M:%S") << "] "
	          << "Wait for 3 seconds." << std::endl;
	std::this_thread::sleep_for(std::chrono::seconds(3));
	transferState->cancel();

	try {
		(void)transferState->future.get();
		std::cerr << "Expected cancelled future to throw an exception." << std::endl;
	} catch (const std::exception& e) {
		auto now2 = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
		std::cout << "[" << std::put_time(std::localtime(&now2), "%Y-%m-%d %H:%M:%S") << "] "
		          << "Transfer cancelled (" << e.what() << ")." << std::endl;
	}
}

void testPauseResume() {
	auto& client = http_client::HttpClient::getDefault();

	std::cout << "Pause and Resume request test..." << std::endl;

	http_client::HttpRequest request;
	request.url = "https://httpbin.org/drip?duration=10&numbytes=1000&code=200&delay=0";
	request.methodName = "GET";

	auto transferState = client.send_request(request);

	auto printTime = []() {
		auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
		std::cout << "[" << std::put_time(std::localtime(&now), "%Y-%m-%d %H:%M:%S") << "] ";
	};

	std::this_thread::sleep_for(std::chrono::seconds(1));
	printTime();
	std::cout << "State: " << static_cast<int>(transferState->get_state()) << " (Ongoing=1)" << std::endl;

	printTime();
	std::cout << "Pausing transfer..." << std::endl;
	transferState->pause();

	while (transferState->get_state() == http_client::HttpClient::TransferState::Pause) {
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	printTime();
	std::cout << "State after pause: " << static_cast<int>(transferState->get_state()) << " (Paused=4)" << std::endl;

	printTime();
	std::cout << "Waiting 3 seconds while paused..." << std::endl;
	std::this_thread::sleep_for(std::chrono::seconds(3));

	printTime();
	std::cout << "Resuming transfer..." << std::endl;
	transferState->resume();

	while (transferState->get_state() == http_client::HttpClient::TransferState::Resume) {
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	printTime();
	std::cout << "State after resume: " << static_cast<int>(transferState->get_state()) << " (Ongoing=1)" << std::endl;

	try {
		auto response = transferState->future.get();
		printTime();
		std::cout << "Transfer completed!" << std::endl;
		printResponse(response);
	} catch (const std::exception& e) {
		printTime();
		std::cerr << "Transfer failed: " << e.what() << std::endl;
	}
}

void testRetry() {
	std::cout << "\n========================================" << std::endl;
	std::cout << "Retry Request Test..." << std::endl;
	std::cout << "========================================" << std::endl;

	auto& client = http_client::HttpClient::getDefault();

	auto printTime = []() {
		auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
		std::cout << "[" << std::put_time(std::localtime(&now), "%Y-%m-%d %H:%M:%S") << "] ";
	};

	// Create request to an endpoint that returns 503 Service Unavailable (will trigger retry)
	http_client::HttpRequest request;
	request.url = "https://httpbin.org/status/503";
	request.methodName = "GET";

	http_client::RetryPolicy retryPolicy;
	retryPolicy.maxRetries = 3;
	retryPolicy.totalTimeout = 30.0f;
	retryPolicy.shouldRetry = http_client::retry::httpStatusCondition({500, 502, 503, 504});
	retryPolicy.getNextRetryTime = http_client::retry::exponentialBackoff(
		1.0,    // baseDelay: 1s
		10.0,   // maxDelay: 10s
		2.0,    // multiplier
		0.2     // jitterFactor
	);

	printTime();
	std::cout << "Sending request with retry (expecting 503 response)..." << std::endl;
	std::cout << "Max retries: " << retryPolicy.maxRetries << std::endl;

	auto startTime = std::chrono::high_resolution_clock::now();
	auto transferState = client.send_request(request, http_client::RequestPolicy(), retryPolicy);

	try {
		auto response = transferState->future.get();
		auto endTime = std::chrono::high_resolution_clock::now();
		auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(endTime - startTime);

		if (auto ctx = transferState->getRetryContext()) {
			const auto& attempts = ctx->get().attempts;
			for (size_t i = 0; i < attempts.size(); ++i) {
				std::cout << "  Attempt " << (i + 1) << " - Status: " << attempts[i].response.status
				          << ", CURL code: " << attempts[i].curlCode << std::endl;
			}
		}

		printTime();
		std::cout << "Request completed after " << duration.count() / 1000.0 << "s" << std::endl;
		std::cout << "Final status: " << response.status << std::endl;
		std::cout << "Total attempts: " << transferState->getAttempt() << std::endl;
	} catch (const std::exception& e) {
		printTime();
		std::cerr << "Request failed: " << e.what() << std::endl;
	}

	std::cout << "\n--- Testing successful request with retry policy ---" << std::endl;

	http_client::HttpRequest successRequest;
	successRequest.url = "https://httpbin.org/get";
	successRequest.methodName = "GET";

	printTime();
	std::cout << "Sending request (expecting 200 response, no retry needed)..." << std::endl;

	auto response = client.request(successRequest, http_client::RequestPolicy(), retryPolicy);

	printTime();
	std::cout << "Response status: " << response.status << std::endl;
	std::cout << "Body length: " << response.body.length() << " bytes" << std::endl;
}

int main() {
	std::cout << "========================================" << std::endl;
	std::cout << "   HttpClient.hpp Example" << std::endl;
	std::cout << "========================================" << std::endl << std::endl;

	std::cout << "Note: These examples require an internet connection" << std::endl;
	std::cout << "      to reach https://httpbin.org/" << std::endl << std::endl;

	try {
		std::cout << "\n[1] Basic GET (blocking mode)" << std::endl;
		std::cout << "----------------------------------------" << std::endl;
		testGET();

		std::cout << "\n[2] Basic POST (blocking mode)" << std::endl;
		std::cout << "----------------------------------------" << std::endl;
		testPOST();

		std::cout << "\n[3] Async Concurrent Requests" << std::endl;
		testAsyncConcurrent();

		std::cout << "\n[4] Cancel Request" << std::endl;
		testCancel();

		std::cout << "\n[5] Pause and Resume Request" << std::endl;
		std::cout << "----------------------------------------" << std::endl;
		testPauseResume();

		std::cout << "\n[6] Retry Request" << std::endl;
		std::cout << "----------------------------------------" << std::endl;
		testRetry();

		auto& client = http_client::HttpClient::getDefault();

		std::cout << "\nAverage download speed over configured window (bytes/s): "
		          << std::to_string(client.downlinkSpeed());
		std::cout << "\nAverage upload speed over configured window (bytes/s): "
		          << std::to_string(client.uplinkSpeed()) << std::endl;

		return 0;
	} catch (const std::exception& e) {
		std::cerr << "Failed with exception: " << e.what() << std::endl;
		return 1;
	}
}
