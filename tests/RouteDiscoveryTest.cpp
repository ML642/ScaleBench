#include "Config/RouteDiscovery.hpp"
#include <gtest/gtest.h>
#include <fstream>
#include <random>

namespace scalebench {
namespace {

TEST(RouteDiscovery, SwaggerBaseAndPublicParameters) {
    auto routes = openapi_routes(R"({
        "swagger":"2.0", "basePath":"/api/",
        "paths":{
            "/products/{id}":{"parameters":[{"in":"path","name":"id","type":"integer","minimum":2}],
                "get":{"parameters":[{"in":"query","name":"date","type":"string","required":true}]}},
            "/items":{"get":{"parameters":[{"in":"query","name":"page","required":true,"example":3}]}},
            "/health":{"get":{}}, "/login":{"get":{}}, "/cart":{"post":{}},
            "/me":{"get":{"security":[{"key":[]}]}},
            "/private":{"get":{"parameters":[{"in":"header","name":"x-key","required":true}]}},
            "/invalid":{"get":{"parameters":[{"in":"query"}]}},
            "//outside.invalid":{"get":{}}, "/../other":{"get":{}}
        }
    })");
    ASSERT_TRUE(routes);
    EXPECT_EQ(routes->size(), 2u);
    EXPECT_EQ(routes->at("/api/products/2?date=2030-01-15"), "/api/products/{id}");
    EXPECT_TRUE(routes->contains("/api/items?page=3"));
}

TEST(RouteDiscovery, HandlesInvalidOrProtectedDocuments) {
    EXPECT_FALSE(openapi_routes("<html>home</html>"));
    EXPECT_FALSE(openapi_routes("{}"));
    auto routes = openapi_routes(R"({"openapi":"3.1.0","security":[{"auth":[]}],"paths":{
        "/restricted":{"get":{}},
        "/public/{id}":{"get":{"security":[],"parameters":[{"name":"id","in":"path","schema":{"type":"string","format":"uuid"}}]}}
    }})");
    ASSERT_TRUE(routes);
    ASSERT_EQ(routes->size(), 1u);
    EXPECT_TRUE(routes->contains("/public/00000000-0000-4000-8000-000000000001"));
}

TEST(RouteDiscovery, ExpressMountsAndControllerQueries) {
    const auto folder = std::filesystem::temp_directory_path() / ("scalebench-routes-" + std::to_string(std::random_device{}()));
    ASSERT_TRUE(std::filesystem::create_directory(folder));
    std::ofstream(folder / "app.js") << R"(
        app.use('/api/catalog', catalogRoutes);
        app.get('/ready', ready);
        app.get('/books/:id', getBook);
        app.post('/mutate', post);
    )";
    std::ofstream(folder / "api.ts") << R"(
        export const createCatalogRoutes = () => {
          const router = Router();
          router.get('/shows', controller.listShows);
          router.use(authenticate);
          router.get('/user', controller.getUser);
        }
        listShows: async (req, res) => {
          return service.list(req.query.date, req.query.time, req.query.movieId);
        }
    )";
    const auto routes = source_routes(folder);
    std::filesystem::remove_all(folder);
    EXPECT_EQ(routes.size(), 2u);
    EXPECT_TRUE(routes.contains("/books/1"));
    EXPECT_TRUE(routes.contains("/api/catalog/shows?date=2030-01-15&movieId=1&time=18:00"));
}

}
}
