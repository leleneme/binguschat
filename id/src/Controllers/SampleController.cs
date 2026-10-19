using Binguschat.Id.Models.Responses;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Id.Controllers;

[ApiController]
[Route("hello")]
public sealed class SampleController : ControllerBase
{
    /// <summary>Returns a sample response to check that the service is running.</summary>
    [HttpGet]
    [ProducesResponseType<SampleResponse>(StatusCodes.Status200OK)]
    public ActionResult<SampleResponse> Get() => new SampleResponse("rainy", 16.1f);
}
