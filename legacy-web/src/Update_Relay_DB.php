<?php
/**
 * Legacy GET-based database mutation, not a direct hardware command.
 * Known limitations: no authentication/CSRF protection or parameterized SQL;
 * request text is interpolated. Echo before redirect may also affect headers.
 * Do not treat this as a deployment-ready control endpoint.
 */
  include_once 'database.php';
    echo $_SERVER["REQUEST_METHOD"];
 
    $id = $_GET['id'];
    $status = $_GET['status'];
    echo $id;
    $sql = "UPDATE relays SET status = $status WHERE id=$id"; //update status of relay off or on
    mysqli_query($conn,$sql);
    header('Location: ./relay_toggle.php')
?>