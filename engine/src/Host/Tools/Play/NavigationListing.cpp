// NavigationListing: the per-frame listing of ZOMBI --headless --nav-actors. For every navigation mesh that
// belongs to an actor it prints where the mesh's frame is, what projecting the centre of its first triangle onto the
// mesh finds, and then the points of a short path across that triangle (which exercises the live ABI path calls).
// The lines are read by the check scripts under tools/, so their format stays as it is.
//
// Was: navigation_listing.h / navigation_listing.cpp.
#include "Tools/Play/NavigationListing.h"

#include <cstdio>

#include "Navigation/Implementation.h"

namespace Host::Tools {

namespace {

// A mesh's local "down": the direction -Z (w 0, a direction, not a point) the endpoint looks along
constexpr LyN::Pilot::Vec4 kLocalDirection{0, 0, -1, 0};

}  // namespace

void navigationListing(LyN::Navigation::Implementation& navigation, u32 frameNumber, f32 dt) {
    for (const LyN::Pilot::NavMesh* mesh : navigation.meshes().meshes()) {
        if (mesh->actorId() == -1 || mesh->triangleCount() == 0) continue;
        const Gear::Mat4 meshFrame = mesh->frame();
        const LyN::Pilot::Triangle& triangle = *mesh->triangle(0);

        // the centroid of the first triangle: the mean of its three vertices
        const LyN::Pilot::Vec4 centre =
            (mesh->vertex(triangle.v[0]) + mesh->vertex(triangle.v[1]) + mesh->vertex(triangle.v[2])) * (1.0f / 3.0f);
        LyN::Pilot::PathEndpoint endpoint;

        endpoint.pos = mesh->toWorld(centre);
        endpoint.dir = mesh->directionToWorld(kLocalDirection);
        endpoint.layer = mesh->layer();
        LyN::Pilot::NavIndex projected;
        const bool located = mesh->locate(endpoint, &projected, false);
        const Gear::Vec3 projectedPosition = projected.pos.xyz();

        std::printf("%6u %7.3f nav actor %d mesh %016llX layer %u kind %d frame %.4f,%.4f,%.4f "
                    "project %d at %.4f,%.4f,%.4f\n",
                    frameNumber, frameNumber * dt, mesh->actorId(), (unsigned long long)mesh->id(), mesh->layer(),
                    mesh->kind(), meshFrame.at(0, 3), meshFrame.at(1, 3), meshFrame.at(2, 3), int(located),
                    projectedPosition.x, projectedPosition.y, projectedPosition.z);
        if (!located) continue;

        // A short path entirely on this triangle exercises the live ABI point conversion too.
        const Gear::Vec3 from = mesh->toWorld(centre).xyz();
        const Gear::Vec3 to = mesh->toWorld((centre + mesh->vertex(triangle.v[0])) * 0.5f).xyz();
        navigation::PathRequest request;

        request.start = from;
        request.dest = to;
        request.layer = mesh->layer();
        navigation::Path* path = navigation.pathNew();
        const i32 result = path->compute(&request);
        navigation::PathPoint point;
        u32 pointIndex = 0;

        if (path->pointFirst(&point)) {
            do {
                std::printf("%6u %7.3f nav actor path %d result %d point %u at %.4f,%.4f,%.4f "
                            "up %.4f,%.4f,%.4f noactor %d\n",
                            frameNumber, frameNumber * dt, mesh->actorId(), result, pointIndex++, point.pos.x,
                            point.pos.y, point.pos.z, point.up.x, point.up.y, point.up.z, point.noActor);
            } while (path->pointNext(&point));
        }

        path->release();
    }
}

}  // namespace Host::Tools
